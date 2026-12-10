#pragma once
#include "df_rt.h"
#define CD_B            0ULL
#define CD_VA(v)        ((uint64_t)(v))
#define CD_IN_IMAGE(a)  (df_image_of((uint64_t)(a)) >= 0)
#define CD_IN_TEXT(a)   (df_in_text((uint64_t)(a)))
