#pragma once
#include <atomic>
#include "telemetry.h"

namespace wiki_parser {

struct WikiResult {
    bool      valid = false;
    bool      found = false;
    char      query[128]{};
    char      clean_query[128]{};
    char      article_title[128]{};
    char      target_slug[96]{};
    BodyShape body_shape       = BodyShape::Sedan;
    bool      has_body_shape   = false;
    DriveType drive            = DriveType::RWD;
    bool      has_drive        = false;
    float     cd               = 0.0f;
    bool      has_cd           = false;
    float     weight_kg        = 0.0f;
    bool      has_weight       = false;
    float     front_weight_pct = 52.0f;
    bool      has_front_weight = false;
    bool      auto_applied     = false;
    char      status_msg[128]{"Idle"};
};

void sanitize_car_query(const char* raw, char* outClean, size_t cleanSz, char* outShort, size_t shortSz);
void split_car_fields(const char* rawName, char* outBrand, size_t bSz, char* outModel, size_t mSz, char* outGen, size_t gSz);
void request_lookup(const char* rawQuery, const char* slug, bool autoApplyIfNoProfile);
bool is_busy();
WikiResult get_last_result();
void open_browser_search(const char* rawQuery);
bool stop();

} // namespace wiki_parser
