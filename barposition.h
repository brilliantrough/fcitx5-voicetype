#pragma once

#include <QGuiApplication>
#include <QScreen>

struct BarPosition {
  QScreen *screen;
  QPoint offset;

  QPoint bounded(QSize bar) const {
    const auto room = (screen->size() - bar).expandedTo(QSize(0, 0));
    return {qBound(0, offset.x(), room.width()),
            qBound(0, offset.y(), room.height())};
  }

  BarPosition dragged(QPoint localPointer, QPoint press) const {
    // Wayland reports pointer positions relative to the grabbed surface.
    const QPoint pointer = screen->geometry().topLeft() + offset + localPointer;
    auto *target = QGuiApplication::screenAt(pointer);
    if (!target)
      target = screen;
    return {target, pointer - target->geometry().topLeft() - press};
  }
};
