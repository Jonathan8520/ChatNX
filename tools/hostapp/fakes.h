#pragma once
#include <string>
void fakeQueueText(const std::string& s);   // the next system-keyboard result ("\x01" = cancel)
int  fakeKeyboardCalls();
