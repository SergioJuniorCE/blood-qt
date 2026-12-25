#pragma once
#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32)
#  if defined(bloodqt_EXPORTS)
#    define BQT __declspec(dllexport)
#  else
#    define BQT __declspec(dllimport)
#  endif
#else
#  define BQT __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif
BQT int32_t bqt_open(void);
BQT void bqt_close(void);
BQT void bqt_import(const char *path, size_t len);
BQT int32_t bqt_resources(const char *path, size_t len);
BQT int32_t bqt_load(const char *path, size_t len);
BQT void bqt_text(const char *key, size_t n, const char *value, size_t len);
BQT void bqt_number(const char *key, size_t n, double value);
BQT void bqt_bool(const char *key, size_t n, int32_t value);
BQT int32_t bqt_json(const char *key, size_t n, const char *json, size_t len);
BQT int32_t bqt_wait(int32_t ms);
BQT void bqt_trim(void);
BQT int32_t bqt_fallbacks(const char *fonts, size_t n, const char *instead, size_t len);
BQT int32_t bqt_size(void);
BQT int32_t bqt_read(char *dst, size_t capacity);
#ifdef __cplusplus
}
#endif
