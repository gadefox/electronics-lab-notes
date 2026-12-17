// Cortex-M0 ISP (bit-bang)

#include <Arduino.h>

#define SWCLK_PIN  2
#define SWDIO_PIN  3
#define NRST_PIN   4

#define DHCSR_ADDR      0xE000EDF0UL
#define DCRDR_ADDR      0xE000EDF8UL
#define REGWRPROT_ADDR  0x50000100UL
#define AHBCLK_ADDR     0x50000204UL
#define ISPCON_ADDR     0x5000C000UL
#define ISPADR_ADDR     0x5000C004UL
#define ISPDAT_ADDR     0x5000C008UL
#define ISPCMD_ADDR     0x5000C00CUL
#define ISPTRG_ADDR     0x5000C010UL
#define ISPCHEAT_ADDR   0x5000C01CUL

#define ACK_OK      (1 << 0)
#define ACK_WAIT    (1 << 1)
#define ACK_FAULT   (1 << 2)
#define ACK_PARITY  (1 << 3)

//------------------------------------------------------------------------

static void print_hex32(uint32_t v) {
  Serial.print(F("0x"));
  for (int8_t i = 28; i >= 0; i -= 4)
    Serial.print((v >> i) & 0xF, HEX);
}

static void print_hex(const __FlashStringHelper *name, uint32_t v) {
  Serial.print(name);
  print_hex32(v);
  Serial.println();
}

//------------------------------------------------------------------------

static void nrst_low(void) {
  digitalWrite(NRST_PIN, LOW);
  pinMode(NRST_PIN, OUTPUT);
  Serial.println(F("nRESET down"));
}

static void nrst_free(void) {
  pinMode(NRST_PIN, INPUT);
  Serial.println(F("nRESET free"));
}

static inline void clk_low(void) {
  digitalWrite(SWCLK_PIN, LOW);
}

static inline void clk_high(void) {
  digitalWrite(SWCLK_PIN, HIGH);
}

static inline void dio_out(void) {
  pinMode(SWDIO_PIN, OUTPUT);
}

static inline void dio_in(void) {
  pinMode(SWDIO_PIN, INPUT_PULLUP);
}

static inline void write_bit(uint8_t b) {
  digitalWrite(SWDIO_PIN, b);
  clk_low();
  clk_high();
}

static inline void write_bits(uint32_t v, uint8_t n) {
  for (uint8_t i = 0; i < n; i++)
    write_bit((v >> i) & 1);
}

static inline write32_parity(int32_t data) {
  uint8_t p = 0;

  for (uint8_t i = 0; i < 32; i++) {
    uint8_t b = (data >> i) & 1;
    write_bit(b);
    p ^= b;
  }
  write_bit(p & 1);
}

static inline uint8_t read_bit(void) {
  clk_low();
  uint8_t b = digitalRead(SWDIO_PIN) ? 1 : 0;
  clk_high();
  return b;
}

static inline uint32_t read32_parity(uint8_t &parity) {
  uint32_t val = 0;
  uint8_t par = 0;

  for (uint8_t i = 0; i < 32; i++) {
    uint8_t b = read_bit();
    val |= (uint32_t)b << i;
    par ^= b;
  }

  parity = par;
  return val;
}

//------------------------------------------------------------------------

static inline uint8_t read_ack(void) {
  uint8_t ack = 0;

  for (uint8_t i = 0; i < 3; i++)
    ack |= read_bit() << i;

  return ack;
}

static void turnaround(void) {
  clk_low();
  clk_high();
}

static void line_reset(void) {
  dio_out();

  for (uint8_t i = 0; i < 60; i++)
    write_bit(1);
}

static uint8_t swd_transfer(bool ap, bool rd, uint8_t addr, uint32_t &data) {
  uint8_t a2 = (addr >> 2) & 1;
  uint8_t a3 = (addr >> 3) & 1;
  uint8_t par = (uint8_t)(ap ^ rd ^ a2 ^ a3) & 1;
  uint8_t req = 1 | ((uint8_t)ap << 1) | ((uint8_t)rd << 2) | (a2 << 3) | (a3 << 4) | (par << 5) | (1 << 7);

  dio_out();
  write_bits(req, 8);
  dio_in();
  turnaround();

  uint8_t ack = read_ack();
  if (ack == ACK_OK) {
    if (rd) {
      uint8_t calc;
      uint32_t val = read32_parity(calc);
      uint8_t par = read_bit();

      turnaround();
      dio_out();
      data = val;

      if ((calc & 1) != par)
        ack = ACK_PARITY;
    } else {
      turnaround();
      dio_out();
      write32_parity(data);
    }
  } else {
    turnaround();
    dio_out();
  }

  // idle
  for (uint8_t i = 0; i < 8; i++)
    write_bit(0);

  return ack;
}

static uint8_t transfer(bool ap, bool rd, uint8_t addr, uint32_t &data) {
  uint8_t ack = 0;

  for (uint8_t t = 0; t < 20; t++) {
    ack = swd_transfer(ap, rd, addr, data);
    if (ack != ACK_WAIT)
      break;
  }

  if (ack == ACK_FAULT) {
    // abort
    uint32_t data = 0x1E;
    swd_transfer(false, false, 0x00, data);
  }

  return ack;
}

static inline void abort(void) {
  uint32_t data = 0x1E;
  transfer(false, false, 0x00, data);
}

//------------------------------------------------------------------------

static bool mem_read(uint32_t addr, uint32_t &val) {
  uint32_t _addr = addr;
  if (transfer(true, false, 0x04, _addr) != ACK_OK)
    return false;  // TAR

  uint32_t data = 0;
  if (transfer(true, true, 0x0C, data) != ACK_OK)
    return false;  // DRW (posted)

  if (transfer(false, true, 0x0C, val) != ACK_OK)
    return false;  // RDBUFF

  return true;
}

static bool mem_write(uint32_t addr, uint32_t val) {
  uint32_t _addr = addr;
  if (transfer(true, false, 0x04, _addr) != ACK_OK)
    return false;  // TAR

  uint32_t _val = val;
  if (transfer(true, false, 0x0C, _val) != ACK_OK)
    return false;  // DRW

  uint32_t data = 0;
  if (transfer(false, true, 0x0C, data) != ACK_OK)
    return false;  // RDBUFF

  return true;
}

// init: line reset, JTAG->SWD, DPIDR, power-up debug
static bool swd_init(void) {
  digitalWrite(SWCLK_PIN, HIGH);
  pinMode(SWCLK_PIN, OUTPUT);

  line_reset();
  write_bits(0xE79E, 16);  // JTAG -> SWD
  line_reset();
  write_bits(0, 4);        // idle

  // DPIDR
  uint32_t id = 0;
  uint8_t ack = transfer(false, true, 0x00, id);
  Serial.print(F("DPIDR ack="));
  Serial.println(ack);
  if (ack != ACK_OK) {
    Serial.println(F("init: error ACK"));
    return false;
  }
  print_hex(F("DPIDR = "), id);
  abort();

  // CSYSPWRUPREQ | CDBGPWRUPREQ
  uint32_t val = 0x50000000;
  transfer(false, false, 0x04, val);

  uint32_t st = 0;
  for (uint8_t i = 0; i < 50; i++) {
    transfer(false, true, 0x04, st);
    if ((st & 0xA0000000UL) == 0xA0000000UL)
      break;
    delay(2);
  }
  print_hex(F("CTRL/STAT = "), st);

  // SELECT: AP 0, bank 0
  val = 0;
  transfer(false, false, 0x08, val);

  // CSW: 32-bit, bez auto-increment)
  val = 0x23000002;
  transfer(true, false, 0x00, val);

  return true;
}

// halt (DHCSR = A05F0003)
static void halt(void) {
  if (mem_write(DHCSR_ADDR, 0xA05F0003UL))
    dump_dhcsr();
  else
    Serial.println(F("error: DHCSR write"));
}

static void dump_dhcsr(void) {
  uint32_t val;

  if (mem_read(DHCSR_ADDR, val)) {
    print_hex(F("DHCSR = "), val);
    Serial.print(F("  S_HALT="));
    Serial.print((int)((val >> 17) & 1));
    Serial.print(F(" S_RESET_ST="));
    Serial.println((int)((val >> 25) & 1));
  } else
    Serial.println(F("DHCSR: error"));
}

//------------------------------------------------------------------------

static bool isp_init(void) {
  uint32_t val;

  if (!mem_read(REGWRPROT_ADDR, val))
    return false;

  if (val == 0) {  // 0 = locked -> unlock
    mem_write(REGWRPROT_ADDR, 0x59);
    mem_write(REGWRPROT_ADDR, 0x16);
    mem_write(REGWRPROT_ADDR, 0x88);

    if (!mem_read(REGWRPROT_ADDR, val) || val != 1) {
      Serial.println(F("  error"));
      return false;
    }
  }

  if (!mem_read(AHBCLK_ADDR, val))
    return false;

  mem_write(AHBCLK_ADDR, val | 0x34);  // ISP_EN | SRAM_EN | TICK_EN
  if (!mem_read(ISPCON_ADDR, val))
    return false;

  mem_write(ISPCON_ADDR, val | 0x7D);  // ISPFF (zmaze flag) | LDUEN | CFGUEN | APUEN | SPUEN | ISPEN
  mem_write(ISPCHEAT_ADDR, 1);         // undocumented register
  return true;
}

static bool isp_cmd(uint8_t cmd, uint32_t addr, uint32_t wdata, uint32_t &rdata, uint16_t timeoutMs) {
  mem_write(ISPCMD_ADDR, cmd);
  mem_write(ISPDAT_ADDR, wdata);
  mem_write(ISPADR_ADDR, addr);
  mem_write(ISPTRG_ADDR, 1);  // ISPGO

  uint32_t v;
  bool done = false;

  for (uint16_t i = 0; i < timeoutMs; i++) {
    if (!mem_read(ISPTRG_ADDR, v))
      return false;
    if (!(v & 1)) {
      done = true;
      break;
    }
    delay(1);
  }

  if (!done) {
    Serial.println(F("  ISP timeout"));
    return false;
  }

  uint32_t con;
  if (mem_read(ISPCON_ADDR, con) && (con & 0x40)) {
    print_hex(F("  ISPFF, ISPCON = "), con);
    mem_write(ISPCON_ADDR, con | 0x40);
    return false;
  }

  return mem_read(ISPDAT_ADDR, rdata);
}

static bool isp_read(uint32_t addr, uint32_t &val) {
  if (!isp_init())
    return false;

  return isp_cmd(0x00, addr, 0, val, 300);
}

//------------------------------------------------------------------------

static void dump_config0(void) {
  uint32_t val;

  if (isp_read(0x00300000UL, val)) {
    print_hex(F("CONFIG0 = "), val);
    Serial.print(F("  LOCK (bit1) = "));
    Serial.println((int)((val >> 1) & 1));
  } else
    Serial.println(F("error: CONFIG0"));
}

static void dump_config(void) {
  swd_init();
  halt();
  dump_config0();

  uint32_t val;
  if (isp_read(0x00300004UL, val))
    print_hex(F("CONFIG1 = "), val);
  else
    Serial.println(F("error: CONFIG1"));

  if (mem_write(DCRDR_ADDR, 0xA5A5A5A5UL) && mem_read(DCRDR_ADDR, val))
    print_hex(F("DCRDR = "), val);
  if (mem_write(0x20001000UL, 0x5A5A5A5AUL) && mem_read(0x20001000UL, val))
    print_hex(F("SRAM @ 0x20001000 = "), val);
  else
    Serial.println(F("error: SRAM"));
}

static void erase(void) {
  swd_init();
  halt();

  if (!isp_init()) {
    Serial.println(F("ISP init zlyhal"));
    return;
  }

  uint32_t val;
  if (isp_cmd(0x26, 0, 0, val, 3000))
    Serial.println(F("mass erase: success"));
  else {
    Serial.println(F("mass erase: failed"));
    if (isp_init() && isp_cmd(0x22, 0x00300000UL, 0, val, 500))
      Serial.println(F("page erase CONFIG: success"));
    else
      Serial.println(F("page erase CONFIG failed"));
  }

  dump_config0();
}

//------------------------------------------------------------------------

void test(void) {
  swd_init();

  for (uint8_t i = 0; i < 3; i++)
    dump_dhcsr();

  uint32_t val;
  if (mem_write(0x20000000UL, 0x12345678UL) && mem_read(0x20000000UL, val))
    print_hex(F("SRAM 0x20000000 = "), val);
  else
    Serial.println(F("error: SRAM test"));

  if (mem_read(0x50000000UL, val))
    print_hex(F("PDID 0x50000000 = "), val);
  else
    Serial.println(F("error: read PDID"));
}

void setup(void) {
  Serial.begin(115200);
  digitalWrite(SWCLK_PIN, HIGH);
  pinMode(SWCLK_PIN, OUTPUT);

  dio_in();
  nrst_free();
  Serial.println(F("SWD: i, d, h, r, w, t, c, e, a, n"));
}

static void handle_line(String line) {
  line.trim();
  if (!line.length())
    return;

  const char *s = line.c_str() + 1;
  char *p;
  uint32_t val;

  switch (line[0]) {
    case 'i':
      init();
      break;
    case 'd':
      dump_dhcsr();
      break;
    case 'h':
      halt();
      break;
    case 'r': {
      uint32_t tmp = strtoul(s, NULL, 16);
      if (mem_read(tmp, val))
        print_hex(F("= "), val);
      else
        Serial.println(F("error: read mem"));
      break;
    }
    case 'w': {
      uint32_t tmp = strtoul(s, &p, 16);
      uint32_t val = strtoul(p, NULL, 16);
      Serial.println(mem_write(tmp, val) ? F("ok") : F("error: write mem"));
      break;
    }
    case 't':
      test();
      break;
    case 'c':
      dump_config();
      break;
    case 'e':
      erase();
      break;
    case 'a':
      nrst_low();
      break;
    case 'n':
      nrst_free();
      break;
  }
}

static String line_buf;

void loop() {
  while (Serial.available()) {
    char ch = (char)Serial.read();
    if (ch == '\n' || ch == '\r') {
      if (line_buf.length()) {
        String l = line_buf;
        line_buf = "";
        handle_line(l);
      }
    } else if (line_buf.length() < 80)
      line_buf += ch;
  }
}
