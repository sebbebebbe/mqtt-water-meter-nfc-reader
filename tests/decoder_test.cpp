#include "../water_meter/MeterData.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>

static void record(uint8_t* p, uint32_t raw, uint8_t day, uint8_t month, uint8_t year) {
  for (int i=0; i<4; ++i) p[i] = uint8_t(raw >> (8*i));
  p[4]=day; p[5]=month; p[6]=year; p[7]=0;
}
int main(int argc, char** argv) {
  using namespace MeterData;
  if (argc != 1 && argc != 4) {
    fprintf(stderr, "Usage: decoder_test [data1.bin data2.bin data3.bin]\n");
    return 2;
  }
  // Fictional totals and dates; exercise offsets without publishing private readings.
  for (size_t offset = 32; offset <= 40; offset += 4) {
    uint8_t fixture[124]{};
    record(fixture+offset,123450,0x17,0x06,0x24);
    record(fixture+offset+8,123200,0x16,0x06,0x24);
    record(fixture+offset+16,123000,0x15,0x06,0x24);
    Snapshot decoded{};
    assert(decode(fixture,sizeof(fixture),decoded));
    assert(decoded.offset == offset && decoded.records[0].raw == 123450);
    assert(decoded.records[0].raw - decoded.records[1].raw == 250);
    char date[11]; formatDate(decoded.records[0].date,date,sizeof(date));
    assert(!strcmp(date,"2024-06-17"));
    assert(!decode(fixture,offset+23,decoded));
  }
  puts("PASS synthetic snapshots at offsets 32, 36, 40");
  Snapshot firstCapture{};
  for (int i=1; i<argc; ++i) {
    FILE* f = fopen(argv[i], "rb"); assert(f);
    uint8_t bytes[512]; size_t size=fread(bytes,1,sizeof(bytes),f); fclose(f);
    Snapshot s{}; assert(size == 124 && decode(bytes,size,s));
    assert(s.offset == size_t(44 - 4*i));
    if (i == 1) firstCapture = s;
    else for (unsigned r=0; r<3; ++r) {
      assert(s.records[r].raw == firstCapture.records[r].raw);
      assert(ordinal(s.records[r].date) == ordinal(firstCapture.records[r].date));
    }
    assert(!decode(bytes,s.offset+23,s)); // Incomplete final record.
    printf("PASS capture %d: valid records, expected offset, consistent overlap\n",i);
  }
  uint8_t bytes[48]{}; Snapshot s{};
  assert(!decode(bytes,sizeof(bytes),s));
  record(bytes,102,0x01,0x03,0x24);
  record(bytes+8,101,0x29,0x02,0x24);
  record(bytes+16,100,0x28,0x02,0x24);
  assert(decode(bytes,24,s)); // Leap year and month boundary.
  bytes[5]=0x1a; assert(!decode(bytes,24,s)); bytes[5]=0x03;
  bytes[14]=0x25; assert(!decode(bytes,24,s)); bytes[14]=0x24;
  record(bytes+8,103,0x29,0x02,0x24); assert(!decode(bytes,24,s));
  record(bytes+8,101,0x29,0x02,0x24);
  memcpy(bytes+24,bytes,24); assert(!decode(bytes,sizeof(bytes),s)); // Ambiguous candidates.
  record(bytes,102,0x01,0x01,0x27);
  record(bytes+8,101,0x31,0x12,0x26);
  record(bytes+16,100,0x30,0x12,0x26); assert(decode(bytes,24,s));
  record(bytes,100,0x01,0x01,0x27);
  record(bytes+8,100,0x31,0x12,0x26); assert(decode(bytes,24,s)); // Zero usage is valid.
  puts("PASS truncated/invalid/ambiguous/decreasing records, zero usage, leap/year boundaries");
}
