// SPDX-License-Identifier: LGPL-2.0-or-later

#pragma once

#include <QString>
#include <functional>

class QAction;
class QComboBox;
class QGridLayout;
class QModelIndex;
class QWidget;
class KoStyleManager;
class StylesModel;

struct HomeFontPicker {
    QComboBox *combo = nullptr;
    QString label;
    std::function<void(const QString &)> apply;
};

void installWordsHomeFormatting(QWidget *panel, QGridLayout *grid, const HomeFontPicker &family = {}, const HomeFontPicker &size = {});
bool installWordsHomeStyles(QWidget *panel, StylesModel *model, const std::function<KoStyleManager *()> &manager,
                           const std::function<void(const QModelIndex &)> &apply, QAction *manageAction);
void setWordsHomeSelectedStyle(QWidget *panel, int styleId);
