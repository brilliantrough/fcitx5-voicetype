#pragma once
#include <QJsonObject>
#include <QStringList>
#ifdef Q_OS_WIN
QStringList captureAudioDevices();
bool validHotkey(const QString &text);
bool validateWinImport(const QJsonObject &doc, QString &error);
#else
void notifyFcitxReload();
#endif
