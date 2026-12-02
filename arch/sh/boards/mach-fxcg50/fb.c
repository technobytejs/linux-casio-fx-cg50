// SPDX-License-Identifier: GPL-2.0-only
/*
 * Casio fx-CG50 R61524 framebuffer.
 *
 * A 396x224 RGB565 shadow framebuffer in normal RAM.  The generic sys_*
 * helpers draw into it; the dirty rows are pushed to the controller from a
 * workqueue so console and fbdev users never spin on the slow LCD bus.
 */
#include <linux/fb.h>
#include <linux/ioctl.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/uaccess.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/vmalloc.h>
#include <linux/workqueue.h>

#include "fxcg50-lcd.h"

#define FXCG50_FB_NAME	"fxcg50-fb"
#define FXCG50_FBIO_FLUSH	_IO('F', 0x50)
#define FXCG50_FB_BPP	16
#define FXCG50_FB_STRIDE (FXCG50_PANEL_WIDTH * (FXCG50_FB_BPP / 8))
#define FXCG50_FB_BYTES (FXCG50_FB_STRIDE * FXCG50_PANEL_HEIGHT)

struct fxcg50_fb {
	struct fb_info *info;
	struct work_struct work;
	spinlock_t lock;
	int dirty_y1, dirty_y2;
};

static void fxcg50_fb_mark(struct fxcg50_fb *p, int y, int h)
{
	unsigned long flags;
	int y2 = y + h;

	if (h <= 0)
		return;
	if (y < 0)
		y = 0;
	if (y2 > FXCG50_PANEL_HEIGHT)
		y2 = FXCG50_PANEL_HEIGHT;
	if (y >= y2)
		return;

	spin_lock_irqsave(&p->lock, flags);
	if (y < p->dirty_y1)
		p->dirty_y1 = y;
	if (y2 > p->dirty_y2)
		p->dirty_y2 = y2;
	spin_unlock_irqrestore(&p->lock, flags);

	schedule_work(&p->work);
}

static void fxcg50_fb_work(struct work_struct *work)
{
	struct fxcg50_fb *p = container_of(work, struct fxcg50_fb, work);
	struct fb_info *info = p->info;
	unsigned long flags;
	int y1, y2;

	spin_lock_irqsave(&p->lock, flags);
	y1 = p->dirty_y1;
	y2 = p->dirty_y2;
	p->dirty_y1 = FXCG50_PANEL_HEIGHT;
	p->dirty_y2 = 0;
	spin_unlock_irqrestore(&p->lock, flags);

	if (y2 <= y1)
		return;

	fxcg50_lcd_blit(0, y1, FXCG50_PANEL_WIDTH, y2 - y1,
			(const u16 *)info->screen_buffer +
			y1 * FXCG50_PANEL_WIDTH,
			FXCG50_PANEL_WIDTH);
}

static void fxcg50_fillrect(struct fb_info *info,
			    const struct fb_fillrect *rect)
{
	struct fxcg50_fb *p = info->par;

	sys_fillrect(info, rect);
	fxcg50_fb_mark(p, rect->dy, rect->height);
}

static void fxcg50_copyarea(struct fb_info *info,
			    const struct fb_copyarea *area)
{
	struct fxcg50_fb *p = info->par;

	sys_copyarea(info, area);
	fxcg50_fb_mark(p, area->dy, area->height);
}

static void fxcg50_imageblit(struct fb_info *info,
			     const struct fb_image *image)
{
	struct fxcg50_fb *p = info->par;

	sys_imageblit(info, image);
	fxcg50_fb_mark(p, image->dy, image->height);
}

static int fxcg50_setcolreg(unsigned int regno, unsigned int red,
			    unsigned int green, unsigned int blue,
			    unsigned int transp, struct fb_info *info)
{
	u16 rgb;

	if (regno >= 16)
		return 1;

	rgb = ((red >> 11) & 0x1f) << 11 |
	      ((green >> 10) & 0x3f) << 5 |
	      ((blue >> 11) & 0x1f);
	((u16 *)info->pseudo_palette)[regno] = rgb;
	return 0;
}

static int fxcg50_check_var(struct fb_var_screeninfo *var,
			    struct fb_info *info)
{
	if (var->xres != FXCG50_PANEL_WIDTH ||
	    var->yres != FXCG50_PANEL_HEIGHT)
		return -EINVAL;
	if (var->bits_per_pixel != FXCG50_FB_BPP)
		return -EINVAL;

	var->xres_virtual = FXCG50_PANEL_WIDTH;
	var->yres_virtual = FXCG50_PANEL_HEIGHT;
	var->xoffset = 0;
	var->yoffset = 0;
	return 0;
}

static int fxcg50_fb_mmap(struct fb_info *info, struct vm_area_struct *vma)
{
	unsigned long size = vma->vm_end - vma->vm_start;
	unsigned long off = vma->vm_pgoff << PAGE_SHIFT;
	unsigned long phys = virt_to_phys(info->screen_buffer);

	if (off + size > info->fix.smem_len)
		return -EINVAL;

	return remap_pfn_range(vma, vma->vm_start,
			       (phys + off) >> PAGE_SHIFT, size,
			       vma->vm_page_prot);
}

static ssize_t fxcg50_fb_write(struct fb_info *info, const char __user *buf,
			    size_t count, loff_t *ppos)
{
	loff_t pos = *ppos;
	size_t total = info->fix.smem_len;

	if (pos < 0)
		return -EINVAL;
	if ((size_t)pos >= total)
		return 0;
	if (count > total - (size_t)pos)
		count = total - (size_t)pos;
	if (copy_from_user((char *)info->screen_buffer + pos, buf, count))
		return -EFAULT;

	*ppos = pos + count;
	fxcg50_fb_mark(info->par, 0, FXCG50_PANEL_HEIGHT);
	return count;
}

static int fxcg50_fb_ioctl(struct fb_info *info, unsigned int cmd,
			   unsigned long arg)
{
	(void)arg;
	if (cmd == FXCG50_FBIO_FLUSH) {
		fxcg50_fb_mark(info->par, 0, FXCG50_PANEL_HEIGHT);
		return 0;
	}
	return -ENOTTY;
}

static int fxcg50_set_par(struct fb_info *info)
{
	struct fxcg50_fb *p = info->par;

	info->fix.line_length = FXCG50_FB_STRIDE;
	/* FBIOPUT_VSCREENINFO is the fallback flush path for old userland. */
	fxcg50_fb_mark(p, 0, FXCG50_PANEL_HEIGHT);
	return 0;
}

static const struct fb_ops fxcg50_fb_ops = {
	.owner		= THIS_MODULE,
	.fb_setcolreg	= fxcg50_setcolreg,
	.fb_fillrect	= fxcg50_fillrect,
	.fb_copyarea	= fxcg50_copyarea,
	.fb_imageblit	= fxcg50_imageblit,
	.fb_check_var	= fxcg50_check_var,
	.fb_set_par	= fxcg50_set_par,
	.fb_ioctl	= fxcg50_fb_ioctl,
	.fb_write	= fxcg50_fb_write,
	.fb_mmap	= fxcg50_fb_mmap,
};

static int fxcg50_fb_probe(struct platform_device *pdev)
{
	struct fxcg50_fb *p;
	struct fb_info *info;
	int ret;

	info = framebuffer_alloc(sizeof(*p), &pdev->dev);
	if (!info)
		return -ENOMEM;

	p = info->par;
	spin_lock_init(&p->lock);
	p->dirty_y1 = FXCG50_PANEL_HEIGHT;
	p->dirty_y2 = 0;
	p->info = info;
	INIT_WORK(&p->work, fxcg50_fb_work);

	info->screen_buffer = kzalloc(PAGE_ALIGN(FXCG50_FB_BYTES), GFP_KERNEL);
	if (!info->screen_buffer) {
		ret = -ENOMEM;
		goto err_free;
	}
	info->screen_base = (char __iomem *)info->screen_buffer;

	info->fbops = &fxcg50_fb_ops;
	info->flags = FBINFO_VIRTFB;
	info->pseudo_palette = kzalloc(sizeof(u16) * 16, GFP_KERNEL);
	if (!info->pseudo_palette) {
		ret = -ENOMEM;
		goto err_screen;
	}

	strscpy(info->fix.id, FXCG50_FB_NAME, sizeof(info->fix.id));
	info->fix.smem_start = virt_to_phys(info->screen_buffer);
	info->fix.smem_len = PAGE_ALIGN(FXCG50_FB_BYTES);
	info->fix.type = FB_TYPE_PACKED_PIXELS;
	info->fix.visual = FB_VISUAL_TRUECOLOR;
	info->fix.line_length = FXCG50_FB_STRIDE;
	info->fix.accel = FB_ACCEL_NONE;

	info->var.xres = FXCG50_PANEL_WIDTH;
	info->var.yres = FXCG50_PANEL_HEIGHT;
	info->var.xres_virtual = FXCG50_PANEL_WIDTH;
	info->var.yres_virtual = FXCG50_PANEL_HEIGHT;
	info->var.bits_per_pixel = FXCG50_FB_BPP;
	info->var.red.offset = 11;
	info->var.red.length = 5;
	info->var.green.offset = 5;
	info->var.green.length = 6;
	info->var.blue.offset = 0;
	info->var.blue.length = 5;
	info->var.transp.offset = 0;
	info->var.transp.length = 0;
	info->var.nonstd = 0;

	ret = fb_alloc_cmap(&info->cmap, 256, 0);
	if (ret)
		goto err_palette;

	fxcg50_lcd_init();
	fxcg50_lcd_console_enabled = false;

	ret = register_framebuffer(info);
	if (ret)
		goto err_cmap;

	platform_set_drvdata(pdev, info);
	dev_info(&pdev->dev, "%dx%d RGB565, %u KiB\n",
		 FXCG50_PANEL_WIDTH, FXCG50_PANEL_HEIGHT,
		 info->fix.smem_len >> 10);
	return 0;

err_cmap:
	fb_dealloc_cmap(&info->cmap);
err_palette:
	kfree(info->pseudo_palette);
err_screen:
	kfree(info->screen_buffer);
err_free:
	framebuffer_release(info);
	return ret;
}

static void fxcg50_fb_remove(struct platform_device *pdev)
{
	struct fb_info *info = platform_get_drvdata(pdev);
	struct fxcg50_fb *p = info->par;

	cancel_work_sync(&p->work);
	unregister_framebuffer(info);
	fb_dealloc_cmap(&info->cmap);
	kfree(info->pseudo_palette);
	kfree(info->screen_buffer);
	framebuffer_release(info);
}

static struct platform_driver fxcg50_fb_driver = {
	.probe = fxcg50_fb_probe,
	.remove = fxcg50_fb_remove,
	.driver = {
		.name = FXCG50_FB_NAME,
	},
};

static int __init fxcg50_fb_init(void)
{
	return platform_driver_register(&fxcg50_fb_driver);
}
device_initcall(fxcg50_fb_init);
