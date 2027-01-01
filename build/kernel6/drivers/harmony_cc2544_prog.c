// SPDX-License-Identifier: GPL-2.0
/*
 * Programmer for the CC2544 RF transceiver of the Harmony Hub and screen remotes, over its TI 8051
 * debug interface: /dev/rffw. Loaded instead of harmony_cc2544 (payload/source/cc2544_fw.c), never at
 * boot; the radio does not work while it is loaded. It takes the same device tree node: the ready
 * line is debug data, the interrupt line debug clock, reset as named.
 *
 *   read   the whole 32 KB flash
 *   write  one write() of exactly 28 KB: the firmware (pages 0 to 27). Pages that differ are erased,
 *          written and read back, page 0 (the reset vector) first erased and last written, so a cut
 *          leaves no half firmware that starts. The result is that of write(). The CC2544's pairing
 *          data (pages 29 and 30) is never touched, and there is no way to erase the whole chip.
 *
 * On the Hub the reset line also resets the Bluetooth chip: stop Bluetooth first. Derived from the /dev/rffw
 * of the Hub's driver (stock cc2544_fw), removed in 58fae45b0. A cut write is repaired by writing
 * again: the debug interface works without a firmware.
 */
#include <linux/delay.h>
#include <linux/fs.h>
#include <linux/gpio/consumer.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/spi/spi.h>
#include <linux/uaccess.h>
#include <linux/vmalloc.h>

#define FW_PAGE		1024
#define FLASH_PAGES	32
#define FW_PAGES	28	/* the firmware's, as the stock driver */

struct prog {
	struct spi_device *spi;
	struct gpio_desc *ready;	/* debug data */
	struct gpio_desc *dc;		/* debug clock */
	struct gpio_desc *reset;
	struct mutex lock;
	struct miscdevice misc;
	u8 page[FW_PAGE];
};

/* 8051 routines of cc2544.ko, run from CC2544 RAM (XDATA 0x0000 = code 0x8000). Byte 7 is the
 * flash page (FADDRH = byte address >> 10). Erase: FADDR = page, FCTL.ERASE, wait while
 * FCTL.BUSY. Write: FADDR = page, FCTL.WRITE, 1024 bytes from XDATA 0x0000 to FWDATA, four at a
 * time, waiting while FCTL.FULL. Both end in 0xA5 (halt, debug breakpoint). */
static const u8 fw_erase_code[29] = {
	0x74, 0x00, 0x90, 0x62, 0x71, 0xF0, 0x74, 0x00, 0x90, 0x62, 0x72, 0xF0, 0x90, 0x62, 0x70,
	0xE0, 0xD2, 0xE0, 0xF0, 0x00, 0x90, 0x62, 0x70, 0xE0, 0xA2, 0xE7, 0x40, 0xF8, 0xA5,
};
static const u8 fw_write_code[116] = {
	0x74, 0x00, 0x90, 0x62, 0x71, 0xF0, 0x74, 0x00, 0x90, 0x62, 0x72, 0xF0, 0x90, 0x62, 0x70,
	0xE0, 0xD2, 0xE1, 0xF0, 0x78, 0x00, 0x79, 0x00, 0xC3, 0xE8, 0x94, 0x00, 0xE9, 0x94, 0x04,
	0xA2, 0xD2, 0x65, 0xD0, 0x33, 0x50, 0x4E, 0x74, 0x00, 0x28, 0xF5, 0x82, 0x74, 0x00, 0x39,
	0xF5, 0x83, 0xE0, 0x90, 0x62, 0x73, 0xF0, 0x74, 0x01, 0x28, 0xF5, 0x82, 0x74, 0x00, 0x39,
	0xF5, 0x83, 0xE0, 0x90, 0x62, 0x73, 0xF0, 0x74, 0x02, 0x28, 0xF5, 0x82, 0x74, 0x00, 0x39,
	0xF5, 0x83, 0xE0, 0x90, 0x62, 0x73, 0xF0, 0x74, 0x03, 0x28, 0xF5, 0x82, 0x74, 0x00, 0x39,
	0xF5, 0x83, 0xE0, 0x90, 0x62, 0x73, 0xF0, 0x90, 0x62, 0x70, 0xE0, 0xA2, 0xE6, 0x40, 0xF8,
	0xE8, 0x24, 0x04, 0xF8, 0xE9, 0x34, 0x00, 0xF9, 0x80, 0xA4, 0xA5,
};
#define FW_CODE_PAGE	7	/* index of the page byte in both routines */

#define DBG_GET_CHIP_ID	0x68
#define DBG_READ_STATUS	0x34
#define DBG_RESUME	0x4C
#define DBG_INSTR1	0x55
#define DBG_INSTR2	0x56
#define DBG_INSTR3	0x57
#define STATUS_HALTED	0x20
#define CHIP_ID_CC2544	0x44

static void dbg_clock(struct prog *c, int v)
{
	gpiod_set_value(c->dc, v);
	ndelay(20);
}

static void dbg_out(struct prog *c, u8 b)
{
	udelay(2);
	gpiod_direction_output(c->ready, 0);
	for (int i = 7; i >= 0; i--) {
		gpiod_set_value(c->dc, 1);
		ndelay(20);
		gpiod_set_value(c->ready, (b >> i) & 1);
		dbg_clock(c, 0);
	}
}

static u8 dbg_in(struct prog *c)
{
	u8 b = 0;

	for (int i = 0; i < 8; i++) {
		dbg_clock(c, 1);
		b = (b << 1) | !!gpiod_get_value(c->ready);
		dbg_clock(c, 0);
	}
	return b;
}

/* the CC2544 pulls the data line low when its answer is ready; high: one byte to skip */
static void dbg_wait(struct prog *c)
{
	gpiod_direction_input(c->ready);
	udelay(2);
	if (gpiod_get_value(c->ready)) {
		dbg_in(c);
		udelay(2);
	}
}

static u8 dbg_cmd(struct prog *c, const u8 *b, int n)
{
	for (int i = 0; i < n; i++)
		dbg_out(c, b[i]);
	dbg_wait(c);
	return dbg_in(c);
}

static u8 dbg_instr1(struct prog *c, u8 op)
{
	return dbg_cmd(c, (u8[]){ DBG_INSTR1, op }, 2);
}

static u8 dbg_instr3(struct prog *c, u8 op, u8 a, u8 b)
{
	return dbg_cmd(c, (u8[]){ DBG_INSTR3, op, a, b }, 4);
}

/* reset low with two clock pulses: the CC2544 starts in debug mode */
static void dbg_enter(struct prog *c)
{
	gpiod_direction_output(c->dc, 0);
	gpiod_direction_output(c->ready, 0);
	gpiod_set_value(c->reset, 0);
	msleep(20);
	gpiod_set_value(c->reset, 1);
	msleep(10);
	dbg_clock(c, 1);
	dbg_clock(c, 0);
	dbg_clock(c, 1);
	dbg_clock(c, 0);
	msleep(10);
	gpiod_set_value(c->reset, 0);
}

/* back to the RF firmware: a plain reset, lines to inputs */
static void dbg_leave(struct prog *c)
{
	gpiod_direction_input(c->ready);
	gpiod_direction_input(c->dc);
	gpiod_set_value(c->reset, 1);
	msleep(20);
	gpiod_set_value(c->reset, 0);
}

static void dbg_read_page(struct prog *c, unsigned int addr, u8 *buf)
{
	dbg_instr3(c, 0x75, 0xC7, 0);			/* MOV MEMCTR,#0 */
	dbg_instr3(c, 0x90, addr >> 8, addr & 0xff);	/* MOV DPTR,#addr */
	for (int i = 0; i < FW_PAGE; i++) {
		dbg_instr1(c, 0xE4);			/* CLR A */
		buf[i] = dbg_instr1(c, 0x93);		/* MOVC A,@A+DPTR */
		dbg_instr1(c, 0xA3);			/* INC DPTR */
		if (!(i & 63))
			cond_resched();
	}
}

static void dbg_write_xdata(struct prog *c, unsigned int addr, const u8 *buf, int len)
{
	dbg_instr3(c, 0x90, addr >> 8, addr & 0xff);	/* MOV DPTR,#addr */
	for (int i = 0; i < len; i++) {
		dbg_cmd(c, (u8[]){ DBG_INSTR2, 0x74, buf[i] }, 3);	/* MOV A,#b */
		dbg_instr1(c, 0xF0);			/* MOVX @DPTR,A */
		dbg_instr1(c, 0xA3);			/* INC DPTR */
	}
}

/* run an 8051 routine loaded at XDATA xaddr until it halts (0xA5) */
static int dbg_run(struct prog *c, unsigned int xaddr, unsigned int wait_us)
{
	int i;

	dbg_instr3(c, 0x02, (0x8000 + xaddr) >> 8, (0x8000 + xaddr) & 0xff);	/* LJMP: PC */
	dbg_instr3(c, 0x75, 0xC7, 8);			/* MEMCTR: RAM in code space */
	dbg_cmd(c, (u8[]){ DBG_RESUME }, 1);
	for (i = 0; i < 100; i++) {
		if (dbg_cmd(c, (u8[]){ DBG_READ_STATUS }, 1) & STATUS_HALTED)
			break;
		usleep_range(wait_us, wait_us + 50);
	}
	dbg_instr3(c, 0x75, 0xC7, 0);
	return i < 100 ? 0 : -ETIMEDOUT;
}

static int fw_chip_id(struct prog *c)
{
	u8 id;

	dbg_out(c, DBG_GET_CHIP_ID);
	dbg_wait(c);
	id = dbg_in(c);
	dbg_in(c);	/* revision */
	return id;
}

static int prog_start(struct prog *c)
{
	int id;

	dbg_enter(c);
	id = fw_chip_id(c);
	if (id == CHIP_ID_CC2544)
		return 0;
	dev_err(&c->spi->dev, "chip id 0x%02x, not a CC2544\n", id);
	return -ENODEV;
}

static int prog_erase(struct prog *c, unsigned int page)
{
	u8 code[sizeof(fw_erase_code)];

	memcpy(code, fw_erase_code, sizeof(code));
	code[FW_CODE_PAGE] = page;
	dbg_write_xdata(c, 0, code, sizeof(code));
	return dbg_run(c, 0, 1000);
}

/* page erased before */
static int prog_page(struct prog *c, unsigned int page, const u8 *src)
{
	u8 code[sizeof(fw_write_code)];
	int ret;

	if (memchr_inv(src, 0xff, FW_PAGE)) {
		dbg_write_xdata(c, 0, src, FW_PAGE);
		memcpy(code, fw_write_code, sizeof(code));
		code[FW_CODE_PAGE] = page;
		dbg_write_xdata(c, FW_PAGE, code, sizeof(code));
		ret = dbg_run(c, FW_PAGE, 100);
		if (ret)
			return ret;
	}
	dbg_read_page(c, page * FW_PAGE, c->page);
	return memcmp(c->page, src, FW_PAGE) ? -EIO : 0;
}

static int prog_firmware(struct prog *c, const u8 *fw)
{
	struct device *dev = &c->spi->dev;
	unsigned int page, changed = 0;
	u32 differ = 0;
	int ret = 0;

	for (page = 0; page < FW_PAGES; page++) {
		dbg_read_page(c, page * FW_PAGE, c->page);
		if (memcmp(c->page, fw + page * FW_PAGE, FW_PAGE))
			differ |= BIT(page);
	}
	if (!differ)
		return 0;
	differ |= BIT(0);
	ret = prog_erase(c, 0);
	for (page = 1; !ret && page <= FW_PAGES; page++) {
		unsigned int p = page % FW_PAGES;

		if (!(differ & BIT(p)))
			continue;
		if (p)
			ret = prog_erase(c, p);
		if (!ret)
			ret = prog_page(c, p, fw + p * FW_PAGE);
		if (ret)
			dev_err(dev, "page %u not written (%d)\n", p, ret);
		changed++;
	}
	if (!ret)
		dev_info(dev, "%u pages written and read back\n", changed);
	return ret;
}

static struct prog *to_prog(struct file *f)
{
	return container_of(f->private_data, struct prog, misc);
}

static ssize_t prog_read(struct file *f, char __user *ubuf, size_t len, loff_t *off)
{
	struct prog *c = to_prog(f);
	unsigned int page = *off / FW_PAGE, in = *off % FW_PAGE;
	int ret;

	if (*off < 0 || page >= FLASH_PAGES)
		return 0;
	len = min_t(size_t, len, FW_PAGE - in);
	mutex_lock(&c->lock);
	ret = prog_start(c);
	if (!ret)
		dbg_read_page(c, page * FW_PAGE, c->page);
	dbg_leave(c);
	if (!ret && copy_to_user(ubuf, c->page + in, len))
		ret = -EFAULT;
	mutex_unlock(&c->lock);
	if (ret)
		return ret;
	*off += len;
	return len;
}

static ssize_t prog_write(struct file *f, const char __user *ubuf, size_t len, loff_t *off)
{
	struct prog *c = to_prog(f);
	u8 *fw;
	int ret;

	if (*off || len != FW_PAGES * FW_PAGE)
		return -EINVAL;
	fw = vmalloc(len);
	if (!fw)
		return -ENOMEM;
	ret = -EFAULT;
	if (copy_from_user(fw, ubuf, len))
		goto out;
	ret = -EINVAL;
	if (fw[0] != 0x02)	/* LJMP at the reset vector */
		goto out;
	mutex_lock(&c->lock);
	ret = prog_start(c);
	if (!ret)
		ret = prog_firmware(c, fw);
	dbg_leave(c);
	mutex_unlock(&c->lock);
out:
	vfree(fw);
	return ret ? ret : len;
}

static const struct file_operations prog_fops = {
	.owner		= THIS_MODULE,
	.read		= prog_read,
	.write		= prog_write,
};

static int prog_probe(struct spi_device *spi)
{
	struct device *dev = &spi->dev;
	struct prog *c;

	c = devm_kzalloc(dev, sizeof(*c), GFP_KERNEL);
	if (!c)
		return -ENOMEM;
	c->spi = spi;
	mutex_init(&c->lock);
	c->ready = devm_gpiod_get(dev, "ready", GPIOD_IN);
	if (IS_ERR(c->ready))
		return dev_err_probe(dev, PTR_ERR(c->ready), "ready-gpios\n");
	c->reset = devm_gpiod_get(dev, "reset", GPIOD_OUT_LOW);
	if (IS_ERR(c->reset))
		return dev_err_probe(dev, PTR_ERR(c->reset), "reset-gpios\n");
	c->dc = devm_gpiod_get(dev, "dc", GPIOD_IN);
	if (IS_ERR(c->dc))
		return dev_err_probe(dev, PTR_ERR(c->dc), "dc-gpios\n");
	c->misc.minor = MISC_DYNAMIC_MINOR;
	c->misc.name = "rffw";
	c->misc.fops = &prog_fops;
	c->misc.mode = 0600;
	spi_set_drvdata(spi, c);
	return misc_register(&c->misc);
}

static void prog_remove(struct spi_device *spi)
{
	struct prog *c = spi_get_drvdata(spi);

	misc_deregister(&c->misc);
}

static const struct of_device_id prog_of_match[] = {
	{ .compatible = "logitech,harmony-remote-cc2544" },
	{ .compatible = "logitech,harmony-hub-cc2544" },
	{}
};

static const struct spi_device_id prog_ids[] = {
	{ "harmony-remote-cc2544" },
	{ "harmony-hub-cc2544" },
	{}
};

/* no MODULE_DEVICE_TABLE: nothing loads this module by itself */
static struct spi_driver prog_driver = {
	.probe		= prog_probe,
	.remove		= prog_remove,
	.id_table	= prog_ids,
	.driver		= {
		.name = "harmony-cc2544-prog",
		.of_match_table = prog_of_match,
	},
};
module_spi_driver(prog_driver);

MODULE_DESCRIPTION("Harmony CC2544 firmware programmer (/dev/rffw)");
MODULE_LICENSE("GPL");
