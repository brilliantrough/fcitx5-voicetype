#pragma once
#ifndef VOICETYPE_FIXTURE
#include <functional>
class QNetworkAccessManager;
class QPushButton;
class QLabel;
struct PolishProfile;
void testPolish(QNetworkAccessManager &network, const PolishProfile &profile,
                QPushButton *testPolishBtn, QLabel *testPolishStatus,
                std::function<bool()> sameProfile);
#endif
