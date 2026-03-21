#pragma once
#include <atomic>
#include <cstdint>
#include <cstring>

static const int BUF_SIZE = 16;

// ── int ───────────────────────────────────────────────────────────────────────
struct SlotInt    { std::atomic<uint64_t> seq; int value; };
struct BufInt     { std::atomic<uint64_t> write_seq; SlotInt  slots[BUF_SIZE]; };

// ── double ────────────────────────────────────────────────────────────────────
struct SlotDouble { std::atomic<uint64_t> seq; double value; };
struct BufDouble  { std::atomic<uint64_t> write_seq; SlotDouble slots[BUF_SIZE]; };

// ── int array [17] ────────────────────────────────────────────────────────────
struct SlotIntArr { std::atomic<uint64_t> seq; int value[17]; };
struct BufIntArr  { std::atomic<uint64_t> write_seq; SlotIntArr slots[BUF_SIZE]; };

// ── string (fixed 256 bytes) ──────────────────────────────────────────────────
static const int STR_MAX = 256;
struct SlotStr    { std::atomic<uint64_t> seq; char value[STR_MAX]; };
struct BufStr     { std::atomic<uint64_t> write_seq; SlotStr slots[BUF_SIZE]; };

// ── char ──────────────────────────────────────────────────────────────────────
struct SlotChar   { std::atomic<uint64_t> seq; char value; };
struct BufChar    { std::atomic<uint64_t> write_seq; SlotChar slots[BUF_SIZE]; };

// ── shm names ─────────────────────────────────────────────────────────────────
static const char *SHM_INT     = "/shm_int";
static const char *SHM_DOUBLE  = "/shm_double";
static const char *SHM_INTARR  = "/shm_intarr";
static const char *SHM_STR     = "/shm_str";
static const char *SHM_CHAR    = "/shm_char";
