#pragma once

#include "vexis/transport/dds/dds_service.h"

#ifndef DEFINE_DDS_SERVICE
#define DEFINE_DDS_SERVICE(REQ_TYPE, RES_TYPE, ALIAS_NAME) \
    using ALIAS_NAME = DDSService<REQ_TYPE, RES_TYPE>;
#endif
