#include "config/voice_config.h"
#include "windows/win_fullscreen.h"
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
  {
    // Fullscreen class filter & geometry policy (normal taskbar vs auto-hide /
    // taskbar-less secondary monitor).
    if (!vt::isIgnoredFullscreenClass(L"WorkerW") ||
        !vt::isIgnoredFullscreenClass(L"progman") ||
        !vt::isIgnoredFullscreenClass(L"Shell_TrayWnd") ||
        vt::isIgnoredFullscreenClass(L"Chrome_WidgetWin_1") ||
        vt::isIgnoredFullscreenClass(L"ApplicationFrameWindow"))
      qFatal("Unexpected fullscreen class filter result");

    const vt::FullscreenRect mon{0, 0, 1920, 1080};
    const vt::FullscreenRect work{0, 0, 1920, 1032};
    // Normal maximized window stops at taskbar -> not fullscreen.
    if (vt::isFullscreenCandidate({work, mon, work, true, true, true}))
      qFatal("Maximized window with visible taskbar misclassified as fullscreen");
    // Browser F11 / HTML5 video / borderless game covering monitor -> fullscreen.
    if (!vt::isFullscreenCandidate({mon, mon, work, false, false, false}))
      qFatal("Borderless fullscreen window not detected");
    // 1px DPI rounding tolerance -> still fullscreen.
    if (!vt::isFullscreenCandidate(
            {{1, 1, 1919, 1079}, mon, work, false, false, false}))
      qFatal("1px DPI-rounded fullscreen window not detected");
    // Multi-monitor spanning fullscreen -> fullscreen.
    if (!vt::isFullscreenCandidate(
            {{-1920, 0, 1920, 1080}, mon, work, false, false, false}))
      qFatal("Spanning fullscreen window not detected");
    // Maximized normal window on auto-hide / taskbar-less secondary monitor ->
    // NOT fullscreen.
    if (vt::isFullscreenCandidate({mon, mon, mon, true, true, true}))
      qFatal("Maximized window on taskbar-less monitor misclassified");
    // Borderless fullscreen on taskbar-less secondary monitor -> fullscreen.
    if (!vt::isFullscreenCandidate({mon, mon, mon, false, false, false}))
      qFatal("Borderless fullscreen on taskbar-less monitor not detected");

    vt::BarVisibility vis;
    if (!vis.shouldShow())
      qFatal("Default bar visibility should be visible");
    vis.fullscreenHidden = true;
    if (vis.shouldShow())
      qFatal("Bar should hide during fullscreen");
    vis.fullscreenHidden = false;
    if (!vis.shouldShow())
      qFatal("Bar should restore after fullscreen");
    vis.userHidden = true;
    vis.fullscreenHidden = true;
    vis.fullscreenHidden = false;
    if (vis.shouldShow())
      qFatal("Exiting fullscreen must not override user-hidden state");
  }
  qInfo("PASS: Windows preview");
}
