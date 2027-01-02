// Synthetic session snapshots for the hosted x86-64 kernel fixture only.
#pragma once
#include "native_vm16.h"
#include <stdbool.h>
#include <stdint.h>

enum { SESSION_BYTES = LAB_VM16_PAGE + 53, SESSION_LIMIT = 3 };
bool lab_session_valid(const uint8_t *bytes, unsigned generation);
void lab_session_advance(uint8_t *out, const uint8_t *previous, unsigned generation);
