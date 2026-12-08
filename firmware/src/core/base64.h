#pragma once
// RFC 4648 base64 (HTTP Basic auth, simulator frame dumps).
#include <stddef.h>
#include <stdint.h>

#include <string>

std::string base64Encode(const uint8_t *data, size_t n);
bool base64Decode(const std::string &in, std::string &out);   // false on invalid input
