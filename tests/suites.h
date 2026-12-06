// Every suite lives in its own .cpp but they all link into ONE executable.
// That is deliberate: a freshly compiled, unsigned .exe is exactly what
// real-time antivirus stops to inspect, so producing one binary instead of five
// keeps the noise down (and run.sh only relinks when a source actually changed).
#pragma once

int run_json();
int run_kilo();
int run_catalog();
int run_util();
int run_store();
int run_i18n();
int run_image(const char* pngPath, const char* jpgPath);
int run_history();
int run_speech();
