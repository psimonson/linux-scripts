#ifndef TWIDS_CTL_OUTPUT_H
#define TWIDS_CTL_OUTPUT_H

#include "twids/platform.h"

void twids_print_status(const char *body);
void twids_print_events(const char *body);
void twids_print_conns(const char *body);
void twids_print_policy(const char *body);
void twids_print_hooks(const char *body);
void twids_print_raw(const char *body);

#endif
