// Linux-only helpers.
#pragma once
#include "common.hpp"

bool lockInstance(const char *name);   // false if another process holds it
void initHttp();                       // loads libcurl; call before starting threads
int showConfigureDialog();             // GTK 3 dialog; returns the exit code
