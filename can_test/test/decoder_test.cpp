#include "../src/decoder.h"
#include <stdio.h>

static void report(const char *message) {
  puts(message);
}

int main() {
  return selftest(report) ? 0 : 1;
}
