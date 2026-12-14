#pragma once
// Main-thread-only CPU-rendered status screen; no Vulkan or game assets.
bool lab_screen_open();
bool lab_screen_update(const char *suite, unsigned completed, unsigned failures, bool persistence_error, unsigned total = 11);
