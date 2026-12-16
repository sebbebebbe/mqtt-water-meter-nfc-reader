#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>

namespace MeterData {
struct Date { uint16_t year; uint8_t month, day; };
struct Record { uint32_t raw; Date date; };
struct Snapshot { Record records[3]; size_t offset; };
inline int bcd(uint8_t value) {
  if ((value & 15) > 9 || (value >> 4) > 9) return -1;
  return (value >> 4) * 10 + (value & 15);
}
inline bool leap(unsigned year) {
  return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
}
inline unsigned daysInMonth(unsigned year, unsigned month) {
  const uint8_t days[] = {31,28,31,30,31,30,31,31,30,31,30,31};
  return month == 2 ? 28 + leap(year) : days[month - 1];
}
inline bool parseDate(const uint8_t* p, Date& out) {
  int day = bcd(p[0]), month = bcd(p[1]), year = bcd(p[2]);
  if (p[3] || year < 0 || month < 1 || month > 12 || day < 1) return false;
  out = {uint16_t(2000 + year), uint8_t(month), uint8_t(day)};
  return unsigned(day) <= daysInMonth(out.year, out.month);
}
inline uint32_t ordinal(const Date& d) {
  uint32_t n = d.day;
  for (unsigned y = 2000; y < d.year; ++y) n += leap(y) ? 366 : 365;
  for (unsigned m = 1; m < d.month; ++m) n += daysInMonth(d.year, m);
  return n;
}
inline uint32_t little32(const uint8_t* p) {
  return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}
// Require an unambiguous run of THREE consecutive days, newest first, with
// nondecreasing cumulative totals. Never interpret arbitrary date-like bytes alone.
inline bool decode(const uint8_t* bytes, size_t size, Snapshot& out) {
  unsigned matches = 0;
  for (size_t off = 0; off + 24 <= size; off += 4) {
    Snapshot candidate{};
    candidate.offset = off;
    bool valid = true;
    for (unsigned i = 0; i < 3; ++i) {
      const uint8_t* p = bytes + off + 8 * i;
      candidate.records[i].raw = little32(p);
      if (!parseDate(p + 4, candidate.records[i].date)) { valid = false; break; }
      if (i && (ordinal(candidate.records[i - 1].date) != ordinal(candidate.records[i].date) + 1 ||
                candidate.records[i - 1].raw < candidate.records[i].raw)) {
        valid = false; break;
      }
    }
    if (valid) { out = candidate; ++matches; }
  }
  return matches == 1;
}
inline void formatDate(const Date& d, char* out, size_t size) {
  snprintf(out, size, "%04u-%02u-%02u", unsigned(d.year), unsigned(d.month), unsigned(d.day));
}
} // namespace MeterData
