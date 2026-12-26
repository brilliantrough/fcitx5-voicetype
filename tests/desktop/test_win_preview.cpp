#include "config/voice_config.h"
#include "windows/win_preview.h"
int main() {
  if (!VoiceConfig::validPreviewPosition("bar") ||
      !VoiceConfig::validPreviewPosition("bottom") ||
      !VoiceConfig::validPreviewPosition("caret") ||
      !VoiceConfig::validPreviewPosition("off") ||
      VoiceConfig::validPreviewPosition("sideways") ||
      vt::parsePreviewPosition("unknown") != vt::PreviewPosition::Bar)
    qFatal("Unexpected previewPosition validator behavior");
  {
    vt::PreviewAnchorInput in;
    in.cardWidthPx = 320;
    in.cardHeightPx = 100;
    in.workArea = {0, 0, 1920, 1040};
    in.gapPx = 8;
    in.edgeMarginPx = 8;
    in.bottomMarginPx = 24;
    // Bottom-right corner bar -> expands above and right-aligned (leftward).
    in.mode = vt::PreviewPosition::Bar;
    in.barVisible = true;
    in.barRect = {1740, 990, 1900, 1024};
    const auto br = vt::computePreviewOrigin(in);
    if (br.x != 1580 || br.y != 882)
      qFatal("Bottom-right bar preview placement wrong: (%d, %d)", br.x, br.y);
    // Top-left corner bar -> expands below and left-aligned (rightward).
    in.barRect = {16, 16, 176, 50};
    const auto tl = vt::computePreviewOrigin(in);
    if (tl.x != 16 || tl.y != 58)
      qFatal("Top-left bar preview placement wrong: (%d, %d)", tl.x, tl.y);
    // Hidden bar -> falls back to bottom-center.
    in.barVisible = false;
    const auto fb = vt::computePreviewOrigin(in);
    if (fb.x != 800 || fb.y != 916)
      qFatal("Hidden-bar fallback placement wrong: (%d, %d)", fb.x, fb.y);
    // Explicit bottom mode -> bottom-center regardless of bar position.
    in.mode = vt::PreviewPosition::Bottom;
    in.barVisible = true;
    const auto bm = vt::computePreviewOrigin(in);
    if (bm.x != 800 || bm.y != 916)
      qFatal("Bottom-center preview placement wrong: (%d, %d)", bm.x, bm.y);
    // Caret mode -> directly above anchor when space permits; flips below near
    // top.
    in.mode = vt::PreviewPosition::Caret;
    in.targetAnchor = {500, 400, 502, 420, true};
    const auto above = vt::computePreviewOrigin(in);
    if (above.x != 500 || above.y != 292)
      qFatal("Caret above placement wrong: (%d, %d)", above.x, above.y);
    in.targetAnchor = {500, 40, 502, 60, true};
    const auto below = vt::computePreviewOrigin(in);
    if (below.x != 500 || below.y != 68)
      qFatal("Caret near-top flip placement wrong: (%d, %d)", below.x, below.y);
    // Caret mode without valid anchor -> falls back to bar placement.
    in.targetAnchor = {};
    const auto cfb = vt::computePreviewOrigin(in);
    if (cfb.x != 16 || cfb.y != 58)
      qFatal("Caret fallback to bar wrong: (%d, %d)", cfb.x, cfb.y);
  }
  qInfo("PASS: Windows preview");
}
