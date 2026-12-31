// The checks behind an update, on a PC: test_verify.py says what to check on the serial port.
#include <SandboxKitIoT.h>
#include <platform/Verify.h>

void setup() {
  Serial.begin(115200);
  Serial.println("READY");
}

void loop() {
  if (!Serial.available()) return;
  String line = Serial.readStringUntil('\n');
  line.trim();
  const int a = line.indexOf(' '), b = line.indexOf(' ', a + 1);
  if (a < 0) return;
  if (b > 0) {
    Serial.printf("VERIFY %d\n", sandboxKitVerify(line.substring(0, a), line.substring(a + 1, b), line.substring(b + 1)));
    return;
  }
  // "sha <n>": n bytes, in pieces of all sizes.
  const size_t length = (size_t)line.substring(a + 1).toInt();
  SandboxKitSha256 hash;
  hash.begin();
  uint8_t piece[150];
  for (size_t done = 0, n = 1; done < length; n = n % sizeof(piece) + 1) {
    if (n > length - done) n = length - done;
    for (size_t i = 0; i < n; i++) piece[i] = (uint8_t)((done + i) * 7);
    hash.write(piece, n);
    done += n;
  }
  Serial.println("SHA " + hash.end());
}
