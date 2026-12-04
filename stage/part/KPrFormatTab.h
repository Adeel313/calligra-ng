/* This file is part of the KDE project
   SPDX-FileCopyrightText: 2026 Calligra developers
   SPDX-License-Identifier: LGPL-2.0-or-later
*/

#ifndef KPRFORMATTAB_H
#define KPRFORMATTAB_H

#include <QColor>
#include <QList>
#include <QObject>

class QToolButton;
class QTransform;
class QWidget;

class KPrView;
class KUndo2MagicString;
class KoProperties;
class KoShape;
class KoUnitDoubleSpinBox;

/**
 * Fills the contextual Shape Format tab of Stage.
 *
 * Hosts the preset galleries and selection controls alongside the shape tool.
 */
class KPrFormatTab : public QObject
{
    Q_OBJECT
public:
    KPrFormatTab(KPrView *view, QWidget *page);

private:
    QWidget *createInsertShapesGroup();
    QWidget *createShapeStylesGroup();
    QWidget *createObjectToolsGroup();
    QWidget *createSizeGroup();
    void insertShape(const QString &preset);
    void applyStyle(const QColor &fill, const QColor &stroke, bool filled);
    void updateSizeFields();
    void applySize();
    void rotateSelection(qreal angle);
    void transformSelection(const QList<KoShape *> &shapes, const QTransform &transform, const KUndo2MagicString &label);

    KPrView *m_view;
    QWidget *m_page;
    KoUnitDoubleSpinBox *m_heightBox = nullptr;
    KoUnitDoubleSpinBox *m_widthBox = nullptr;
    bool m_updatingSize = false;
    // Kept alive for the shape tool, which does not take ownership.
    QList<KoProperties *> m_presetProperties;
};

#endif // KPRFORMATTAB_H
