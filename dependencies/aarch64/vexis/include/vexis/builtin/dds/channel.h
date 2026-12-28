#pragma once

#include "vexis/transport/dds/dds_channel.h"

#ifndef DEFINE_DDS_CHANNEL
#define DEFINE_DDS_CHANNEL(MSG_TYPE, ALIAS_NAME) \
    using ALIAS_NAME = DDSChannel<MSG_TYPE>;
#endif
