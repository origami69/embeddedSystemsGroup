#ifndef BACKEND_H
#define BACKEND_H
#include "gui.h"
Gui *backend_open(GtkApplication *app,const char *name,const char *mac,const char *interface);
#endif
