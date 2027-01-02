#pragma once
#include "codec_session.h"
// Synchronous, single test instance. Validate all decoded bytes before forwarding.
void lab_codec_fixture(LabPresentRgba forward, void *context);
