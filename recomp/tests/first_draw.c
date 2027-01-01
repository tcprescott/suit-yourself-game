/* first_draw [wait|skip]
 * Checks what a frame looks like the first time an effect is drawn. No game files are needed.
 *
 * Fortune Street blurs and brightens a frame by shrinking it into the corner of the picture and then
 * drawing over all of it with a new effect. If that last draw is skipped because its shader is still
 * compiling, the small copy stays visible. This does the same with plain colours: a green frame, a red
 * "work copy" in the corner, then a full-screen blue draw whose shader has never been used. The corner
 * must be blue. Each of the 12 rounds uses a different shader. Exits 1 if any corner is not blue.
 *
 * Run it in an empty folder: compiled shaders are saved there, so a second run in the same folder
 * finds them ready. To build it, copy it over aurora-main/examples/simple.c, configure aurora-main
 * with CMake and build the target "simple". Set AURORA_ALLOW_CPU=1 on a machine with no graphics card
 * (needs aurora-cpu-adapter.patch).
 */
#include <aurora/aurora.h>
#include <aurora/event.h>
#include <aurora/gfx.h>
#include <aurora/main.h>
#include <dolphin/gx.h>
#include <dolphin/gx/GXAurora.h>

#include <stdio.h>
#include <string.h>

#define ROUNDS 12
#define GAP 20 /* frames between rounds, so each result arrives before the next */

static void log_callback(AuroraLogLevel level, const char* module, const char* message, unsigned int len) {
  (void)len;
  if (level >= LOG_WARNING || strstr(message, "waited") != NULL) {
    printf("[%s] %s\n", module, message);
  }
}

/* A solid rectangle. `stages` changes the shader but not the colour. */
static void rect(float w, float h, GXColor color, int stages) {
  /* 640x480 pixels, origin at the top left */
  const float proj[4][4] = {{2.f / 640.f, 0, 0, -1}, {0, -2.f / 480.f, 0, 1}, {0, 0, -.1f, -1}, {0, 0, 0, 1}};
  const float view[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};
  GXSetProjection(proj, GX_ORTHOGRAPHIC);
  GXLoadPosMtxImm(view, GX_PNMTX0);
  GXSetCurrentMtx(GX_PNMTX0);
  GXSetViewport(0.f, 0.f, 640.f, 480.f, 0.f, 1.f);
  GXSetScissor(0, 0, 640, 480);
  GXSetCullMode(GX_CULL_NONE);
  GXSetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
  GXSetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_COPY);
  GXSetColorUpdate(GX_TRUE);
  GXSetNumChans(0);
  GXSetNumTexGens(0);
  GXSetTevColor(GX_TEVREG0, color);
  GXSetNumTevStages(stages);
  for (int i = 0; i < stages; ++i) {
    const GXTevColorArg in = i == 0 ? GX_CC_C0 : GX_CC_CPREV;
    const GXTevAlphaArg alpha = i == 0 ? GX_CA_A0 : GX_CA_APREV;
    GXSetTevOrder(GX_TEVSTAGE0 + i, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR_NULL);
    GXSetTevColorIn(GX_TEVSTAGE0 + i, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, in);
    GXSetTevAlphaIn(GX_TEVSTAGE0 + i, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, alpha);
    GXSetTevColorOp(GX_TEVSTAGE0 + i, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevAlphaOp(GX_TEVSTAGE0 + i, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
  }
  GXClearVtxDesc();
  GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
  GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
  GXBegin(GX_QUADS, GX_VTXFMT0, 4);
  GXPosition3f32(0.f, 0.f, -1.f);
  GXPosition3f32(w, 0.f, -1.f);
  GXPosition3f32(w, h, -1.f);
  GXPosition3f32(0.f, h, -1.f);
  GXEnd();
}

int main(int argc, char* argv[]) {
  const bool skip = argc > 1 && strcmp(argv[1], "skip") == 0;
  const AuroraConfig config = {
      .appName = "first_draw", .userPath = "./", .cachePath = "./", .logCallback = &log_callback};
  aurora_initialize(argc, argv, &config);
  static u8 fifo[256 * 1024] __attribute__((aligned(32)));
  GXInit(fifo, sizeof(fifo));
  aurora_set_skip_unready_pipelines(skip);

  const AuroraReadbackStream stream = AuroraReadbackCreateStream();
  const GXColor green = {0, 200, 0, 255}, red = {200, 0, 0, 255}, blue = {0, 0, 200, 255};
  int bad = 0, seen = 0;
  bool exiting = false;
  for (int frame = 0; frame < (ROUNDS + 2) * GAP && !exiting; ++frame) {
    for (const AuroraEvent* e = aurora_update(); e != NULL && e->type != AURORA_NONE; ++e) {
      exiting |= e->type == AURORA_EXIT;
    }
    if (!aurora_begin_frame()) {
      --frame;
      continue;
    }
    rect(640.f, 480.f, green, 1);
    const int round = frame / GAP - 1; /* the first GAP frames get the plain shader ready */
    if (round >= 0 && round < ROUNDS && frame % GAP == 0) {
      const AuroraReadbackPeekRequest corner = {round, AURORA_READBACK_PEEK_ARGB, 40, 40};
      rect(320.f, 240.f, red, 1);
      rect(640.f, 480.f, blue, 2 + round);
      if (!AuroraReadbackCapturePeeks(stream, &corner, 1)) {
        printf("round %d: could not read the picture back\n", round);
      }
    }
    if (round >= 0 && round < ROUNDS && frame % GAP == GAP - 1) {
      u32 pixel = 0;
      AuroraReadbackDest result = {round, &pixel, sizeof(pixel)};
      if (AuroraReadbackGet(stream, &result, 1) && result.found) {
        ++seen;
        const bool ok = (pixel & 0xFF) > 150 && ((pixel >> 16) & 0xFF) < 50;
        bad += !ok;
        printf("round %2d: corner %06x %s\n", round, pixel & 0xFFFFFF, ok ? "ok" : "BAD, the effect was skipped");
      }
    }
    aurora_end_frame();
  }
  aurora_shutdown();
  printf("%s: %d rounds read, %d bad\n", skip ? "skip" : "wait", seen, bad);
  return seen == ROUNDS && bad == 0 ? 0 : 1;
}
