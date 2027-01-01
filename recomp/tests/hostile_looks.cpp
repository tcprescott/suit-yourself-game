// Models and texture packs from strangers against Aurora's real code. Run it with hostile_looks.sh.
#include "gfx/dds_io.hpp"
#include "gfx/picture_limits.hpp"
#include "gfx/png_io.hpp"
#include "gx/gx.hpp"
#include "gx/pipeline.hpp"
#include "gx/regs.hpp"
#include "gx/shader_info.hpp"

#include <gtest/gtest.h>
#include <zlib.h>

#include <cstring>
#include <memory>
#include <random>
#include <vector>

using namespace aurora;
using namespace aurora::gx;

namespace {
using Bytes = std::vector<uint8_t>;

void Put32(Bytes& out, uint32_t value) {
  for (int shift = 24; shift >= 0; shift -= 8) out.push_back(uint8_t(value >> shift));
}

void Xf(uint16_t address, uint32_t value) {
  Bytes data;
  Put32(data, value);
  fifo::handle_xf(address, data);
}

// What a draw makes of the registers. In memory of its own size, so that the address sanitizer sees a write past it.
void Draw() {
  const auto config = std::make_unique<PipelineConfig>();
  populate_pipeline_config(*config, GX_TRIANGLES, GX_VTXFMT0);
  EXPECT_LE(config->shaderConfig.numIndStages, MaxIndStages);
  EXPECT_LE(config->shaderConfig.tevStageCount, MaxTevStages);
  build_shader_info(config->shaderConfig);
}

void Chunk(Bytes& out, const char* name, const Bytes& body) {
  Put32(out, uint32_t(body.size()));
  const size_t start = out.size();
  out.insert(out.end(), name, name + 4);
  out.insert(out.end(), body.begin(), body.end());
  Put32(out, uint32_t(crc32(0, out.data() + start, uInt(out.size() - start))));
}

Bytes Png(uint32_t width, uint32_t height, const Bytes& pixels) {
  Bytes out{0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
  Bytes header;
  Put32(header, width);
  Put32(header, height);
  header.insert(header.end(), {8, 0, 0, 0, 0});  // 8 bits of grey
  Chunk(out, "IHDR", header);
  uLongf size = compressBound(uLong(pixels.size()));
  Bytes packed(size);
  compress(packed.data(), &size, pixels.data(), uLong(pixels.size()));
  packed.resize(size);
  Chunk(out, "IDAT", packed);
  Chunk(out, "IEND", {});
  return out;
}

Bytes Dds(uint32_t width, uint32_t height, size_t pixels) {
  Bytes out(128 + pixels);
  const auto set = [&](size_t place, uint32_t value) { std::memcpy(out.data() + place, &value, 4); };
  set(0, 0x20534444);
  set(4, 124);
  set(12, height);
  set(16, width);
  set(76, 32);
  set(80, 0x40);
  set(88, 32);
  set(92, 0x000000FF);
  set(96, 0x0000FF00);
  set(100, 0x00FF0000);
  set(104, 0xFF000000);
  return out;
}

class HostileLooks : public ::testing::Test {
protected:
  void SetUp() override { g_gxState = GXState{}; }
};

TEST_F(HostileLooks, CountsStopAtWhatExists) {
  Xf(0x103F, 0xFFFFFFFF);
  Xf(0x1009, 0xFFFFFFFF);
  EXPECT_EQ(g_gxState.numTexGens, MaxTexCoord);
  EXPECT_EQ(g_gxState.numChans, 2);
  Draw();
  fifo::handle_bp(0x00FFFFFF);  // all counts of the general mode at their highest
  EXPECT_EQ(g_gxState.numTexGens, MaxTexCoord);
  EXPECT_EQ(g_gxState.numIndStages, MaxIndStages);
  g_gxState.cullMode = GX_CULL_BACK;
  Draw();
}

TEST_F(HostileLooks, MatricesThatDoNotExist) {
  Xf(0x1012, 1);
  for (uint32_t row = 0; row < 64; ++row) {
    for (uint16_t i = 0; i < 8; ++i) Xf(uint16_t(0x1050 + i), row);
    Xf(0x1018, row * 0x01041041u);
    Xf(0x1019, row * 0x00041041u);
    fifo::handle_bp(0x00000001 | 7);
    for (uint8_t reg = 0x28; reg < 0x30; ++reg) fifo::handle_bp(uint32_t(reg) << 24 | 0x040040);
    fifo::handle_bp(0xC0000000 | 0x8888);  // the picture's colour as all four inputs
    Draw();
    for (const auto& tcg : g_gxState.tcgs) EXPECT_LE(tcg.mtx, GX_IDENTITY);
  }
}

// Any registers at all, except those that need a picture to draw on: copies, viewport and scissors.
TEST_F(HostileLooks, RandomRegisters) {
  std::mt19937 random(std::getenv("FUZZ_SEED") ? std::atoi(std::getenv("FUZZ_SEED")) : 1);
  const int rounds = std::getenv("FUZZ_ROUNDS") ? std::atoi(std::getenv("FUZZ_ROUNDS")) : 20000;
  for (int round = 0; round < rounds; ++round) {
    for (int i = 0; i < 12; ++i) {
      const uint32_t value = uint32_t(random());
      switch (random() % 3) {
      case 0:
        if (const uint32_t reg = value >> 24; reg != 0x52 && reg != 0x20 && reg != 0x21 && reg != 0x59) fifo::handle_bp(value);
        break;
      case 1:
        fifo::handle_cp(uint8_t(0x30 + random() % 0x70), value);
        break;
      default:
        Bytes data;
        for (uint32_t n = 1 + random() % 16; n > 0; --n) Put32(data, uint32_t(random()));
        if (const uint32_t to = random() % 0x760; to < 0x700) {
          fifo::handle_xf(uint16_t(to), data);
        } else if (to - 0x700 > 0x1F) {
          fifo::handle_xf(uint16_t(0x1000 + to - 0x700), data);
        } else if (to - 0x700 < 0x1A) {
          data.resize(4);
          fifo::handle_xf(uint16_t(0x1000 + to - 0x700), data);
        }
      }
    }
    // A layout that the game can have, because Aurora ends the game at any other.
    for (auto& type : g_gxState.vtxDesc) type = GX_NONE;
    g_gxState.vtxDesc[GX_VA_POS] = GX_INDEX8;
    Draw();
  }
}

TEST_F(HostileLooks, PicturesOfAnUnlikelySize) {
  const auto good = gfx::png::parse_png_bytes(Png(2, 2, {0, 1, 2, 0, 3, 4}));
  ASSERT_TRUE(good.has_value());
  EXPECT_EQ(good->data.size(), 16u);
  const auto png = [](uint32_t width, uint32_t height) {
    return gfx::png::parse_png_bytes(Png(width, height, Bytes(100))).has_value();
  };
  EXPECT_FALSE(png(1000000, 1000000));  // four terabytes from 100 bytes
  EXPECT_FALSE(png(100000, 100000));
  EXPECT_FALSE(png(gfx::MaxPackPictureSide + 1, 1));
  EXPECT_FALSE(png(1, gfx::MaxPackPictureSide + 1));

  EXPECT_TRUE(gfx::dds::parse_dds_bytes(Dds(2, 2, 16)).has_value());
  EXPECT_FALSE(gfx::dds::parse_dds_bytes(Dds(0x80000000u, 0x80000000u, 64)).has_value());  // 2^64 bytes, so "0"
  EXPECT_FALSE(gfx::dds::parse_dds_bytes(Dds(0xFFFFFFFFu, 0x40000001u, 64)).has_value());
  EXPECT_FALSE(gfx::dds::parse_dds_bytes(Dds(gfx::MaxPackPictureSide + 1, 1, 4 * (gfx::MaxPackPictureSide + 1))).has_value());
}

// Damaged files: any answer is fine, as long as nothing is read or written outside them.
TEST_F(HostileLooks, DamagedPictures) {
  std::mt19937 random(1);
  const Bytes files[] = {Png(16, 16, Bytes(16 * 17)), Dds(8, 8, 256)};
  for (int round = 0; round < 20000; ++round) {
    Bytes file = files[round % 2];
    for (uint32_t n = 1 + random() % 4; n > 0; --n) file[random() % std::min<size_t>(file.size(), 160)] = uint8_t(random());
    if (random() % 4 == 0) file.resize(random() % file.size());
    if (round % 2 == 0) {
      gfx::png::parse_png_bytes(file);
    } else {
      gfx::dds::parse_dds_bytes(file);
      gfx::dds::parse_dds_mip_tail(file, 4);
    }
  }
}
}  // namespace
