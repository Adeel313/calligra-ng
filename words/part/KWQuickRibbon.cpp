// SPDX-License-Identifier: LGPL-2.0-or-later

#include "KWQuickRibbon.h"

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QBoxLayout>
#include <QCheckBox>
#include <QEvent>
#include <QGridLayout>
#include <QLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPointer>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QQuickItem>
#include <QQuickWidget>
#include <QRadioButton>
#include <QScrollArea>
#include <QTimer>
#include <QToolButton>
#include <QVariantMap>
#include <QValidator>
#include <QtMath>
#include <utility>

namespace
{
class RibbonIcons : public QQuickImageProvider
{
public:
    RibbonIcons()
        : QQuickImageProvider(QQuickImageProvider::Pixmap)
    {
    }

    QPixmap requestPixmap(const QString &id, QSize *size, const QSize &requested) override
    {
        const auto button = buttons.value(id.section(QLatin1Char('/'), 0, 0));
        if (!button) {
            const auto image = previews.value(id);
            const QPixmap pixmap = image.pixmap(requested.isValid() ? requested : QSize(72, 36));
            if (size) {
                *size = pixmap.size();
            }
            return pixmap;
        }
        const QPixmap pixmap = button->icon().pixmap(requested.isValid() ? requested : button->iconSize());
        if (size) {
            *size = pixmap.size();
        }
        return pixmap;
    }

    QHash<QString, QPointer<QAbstractButton>> buttons;
    QHash<QString, QIcon> previews;
};

class RibbonControl : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantMap state READ state NOTIFY changed)

public:
    RibbonControl(QWidget *source, QQuickWidget *view, QString iconKey)
        : QObject(view)
        , m_source(source)
        , m_view(view)
        , m_iconKey(std::move(iconKey))
    {
        source->installEventFilter(this);
        if (auto *button = qobject_cast<QAbstractButton *>(source)) {
            connect(button, &QAbstractButton::toggled, this, &RibbonControl::changed);
        } else if (auto *edit = qobject_cast<QLineEdit *>(source)) {
            connect(edit, &QLineEdit::textChanged, this, &RibbonControl::changed);
        }
        connect(source, &QObject::destroyed, view, &QWidget::hide);
    }

    QVariantMap state() const
    {
        if (!m_source) {
            return {};
        }
        if (auto *edit = qobject_cast<QLineEdit *>(m_source)) {
            return {
                {QStringLiteral("input"), true},
                {QStringLiteral("text"), edit->text()},
                {QStringLiteral("label"), edit->accessibleName()},
                {QStringLiteral("tooltip"), edit->toolTip()},
                {QStringLiteral("placeholder"), edit->placeholderText()},
                {QStringLiteral("readOnly"), edit->isReadOnly()},
                {QStringLiteral("echoMode"), int(edit->echoMode())},
                {QStringLiteral("maximumLength"), edit->maxLength()},
                {QStringLiteral("validator"), QVariant::fromValue(const_cast<QValidator *>(edit->validator()))},
                {QStringLiteral("enabled"), edit->isEnabled()},
                {QStringLiteral("available"), true},
                {QStringLiteral("hasMenu"), false},
            };
        }
        const auto *button = qobject_cast<QAbstractButton *>(m_source);
        if (!button) {
            return {};
        }
        const auto *tool = qobject_cast<const QToolButton *>(button);
        const auto *action = tool ? tool->defaultAction() : nullptr;
        const auto display = tool ? tool->toolButtonStyle() : Qt::ToolButtonTextBesideIcon;
        const bool hasIcon = !button->icon().isNull() && display != Qt::ToolButtonTextOnly;
        const bool iconOnly = hasIcon && display == Qt::ToolButtonIconOnly;
        const bool menuOnly = tool && tool->popupMode() == QToolButton::InstantPopup;
        const bool hasMenu = menu() != nullptr;
        const QSize iconSize = button->iconSize();
        return {
            {QStringLiteral("input"), false},
            {QStringLiteral("text"), iconOnly ? QString() : button->text()},
            {QStringLiteral("label"), button->accessibleName().isEmpty() ? button->text() : button->accessibleName()},
            {QStringLiteral("tooltip"), button->toolTip()},
            {QStringLiteral("icon"), hasIcon ? QStringLiteral("image://ribbon/%1/%2").arg(m_iconKey).arg(m_revision) : QString()},
            {QStringLiteral("iconWidth"), iconSize.width()},
            {QStringLiteral("iconHeight"), iconSize.height()},
            {QStringLiteral("underIcon"), display == Qt::ToolButtonTextUnderIcon},
            {QStringLiteral("enabled"), button->isEnabled()},
            {QStringLiteral("available"), !action || action->isVisible()},
            {QStringLiteral("checked"), button->isChecked()},
            {QStringLiteral("checkable"), button->isCheckable()},
            {QStringLiteral("checkbox"), qobject_cast<const QCheckBox *>(button) != nullptr},
            {QStringLiteral("radio"), qobject_cast<const QRadioButton *>(button) != nullptr},
            {QStringLiteral("hasMenu"), hasMenu},
            {QStringLiteral("menuOnly"), menuOnly},
            {QStringLiteral("presetTile"), m_source->property("wordsRibbonPresetTile").toBool()},
            {QStringLiteral("layoutControl"), m_source->property("wordsLayoutControl").toBool()},
        };
    }

    Q_INVOKABLE void activate()
    {
        if (auto *button = qobject_cast<QAbstractButton *>(m_source)) {
            button->click();
        }
    }

    Q_INVOKABLE void openMenu()
    {
        if (QMenu *popup = menu()) {
            popup->popup(m_view->mapToGlobal(QPoint(0, m_view->height())));
        }
    }

    Q_INVOKABLE void editText(const QString &text)
    {
        if (auto *edit = qobject_cast<QLineEdit *>(m_source); edit && edit->text() != text) {
            edit->setText(text);
            Q_EMIT edit->textEdited(edit->text());
        }
    }

    Q_INVOKABLE void acceptText()
    {
        if (auto *edit = qobject_cast<QLineEdit *>(m_source); edit && edit->hasAcceptableInput()) {
            Q_EMIT edit->returnPressed();
        }
    }

    Q_INVOKABLE void finishEditing()
    {
        if (auto *edit = qobject_cast<QLineEdit *>(m_source); edit && edit->hasAcceptableInput()) {
            Q_EMIT edit->editingFinished();
        }
    }

Q_SIGNALS:
    void changed();

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        switch (event->type()) {
        case QEvent::ActionAdded:
        case QEvent::ActionRemoved:
        case QEvent::ActionChanged:
        case QEvent::EnabledChange:
        case QEvent::StyleChange:
        case QEvent::DynamicPropertyChange:
            if (!m_refreshPending) {
                m_refreshPending = true;
                QTimer::singleShot(0, this, [this] {
                    m_refreshPending = false;
                    ++m_revision;
                    Q_EMIT changed();
                    if (m_source) {
                        const QVariantMap presentation = state();
                        m_view->setVisible(presentation.value(QStringLiteral("available")).toBool());
                    }
                });
            }
            break;
        default:
            break;
        }
        return QObject::eventFilter(object, event);
    }

private:
    QMenu *menu() const
    {
        const auto *tool = qobject_cast<QToolButton *>(m_source);
        if (!tool) {
            return nullptr;
        }
        if (auto *popup = tool->menu()) {
            return popup;
        }
        return tool->defaultAction() ? tool->defaultAction()->menu() : nullptr;
    }

    QPointer<QWidget> m_source;
    QQuickWidget *m_view;
    QString m_iconKey;
    int m_revision = 0;
    bool m_refreshPending = false;
};

class RibbonGallery : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList previews READ previews CONSTANT)

public:
    RibbonGallery(QListWidget *source, RibbonIcons *icons, const QString &prefix, QObject *parent)
        : QObject(parent)
        , m_source(source)
        , m_icons(icons)
    {
        for (int row = 0; row < source->count(); ++row) {
            const auto *item = source->item(row);
            const QString key = prefix + QLatin1Char('-') + QString::number(row);
            icons->previews.insert(key, item->icon());
            m_keys.append(key);
            m_previews.append(QVariantMap{
                {QStringLiteral("label"), item->text()},
                {QStringLiteral("description"), item->toolTip()},
                {QStringLiteral("image"), QStringLiteral("image://ribbon/%1").arg(key)},
            });
        }
    }

    ~RibbonGallery() override
    {
        for (const QString &key : std::as_const(m_keys)) {
            m_icons->previews.remove(key);
        }
    }

    QVariantList previews() const { return m_previews; }

    Q_INVOKABLE void activate(int row)
    {
        if (m_source && row >= 0 && row < m_source->count()) {
            m_source->setCurrentRow(row);
            Q_EMIT m_source->itemClicked(m_source->item(row));
        }
    }

private:
    QPointer<QListWidget> m_source;
    RibbonIcons *m_icons;
    QStringList m_keys;
    QVariantList m_previews;
};

class QuickRibbon : public QObject
{
public:
    explicit QuickRibbon(QWidget *ribbon)
        : QObject(ribbon)
        , m_ribbon(ribbon)
        , m_engine(new QQmlEngine(this))
        , m_icons(new RibbonIcons)
    {
        m_engine->addImageProvider(QStringLiteral("ribbon"), m_icons);
        qApp->installEventFilter(this);
    }

    ~QuickRibbon() override
    {
        // The shared QML engine must outlive its views.
        for (const auto &view : std::as_const(m_views)) {
            delete view.data();
        }
    }

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() != QEvent::Show) {
            return false;
        }
        auto *widget = qobject_cast<QWidget *>(object);
        if (!widget || (!qobject_cast<QAbstractButton *>(widget) && !qobject_cast<QLineEdit *>(widget)
                        && widget->objectName() != QLatin1String("ribbonThemeGallery"))
            || !belongsToPage(widget)) {
            return false;
        }
        const QPointer<QWidget> source(widget);
        QTimer::singleShot(0, this, [this, source] {
            if (!source || !source->isVisible()) {
                return;
            }
            if (source->property("wordsQuickRibbonControl").toBool()) {
                source->hide();
            } else {
                replace(source);
            }
        });
        return false;
    }

private:
    static QLayout *containingLayout(QLayout *layout, QWidget *widget)
    {
        if (!layout) {
            return nullptr;
        }
        for (int index = 0; index < layout->count(); ++index) {
            QLayoutItem *item = layout->itemAt(index);
            if (item->widget() == widget) {
                return layout;
            }
            if (QLayout *nested = containingLayout(item->layout(), widget)) {
                return nested;
            }
        }
        return nullptr;
    }

    static void enableHeightExpansion(QWidget *control)
    {
        for (QWidget *widget = control; QWidget *parent = widget->parentWidget(); widget = parent) {
            QLayout *layout = containingLayout(parent->layout(), widget);
            if (!layout) {
                break;
            }
            widget->setSizePolicy(widget->sizePolicy().horizontalPolicy(), QSizePolicy::Expanding);
            widget->setMaximumHeight(QWIDGETSIZE_MAX);
            const int index = layout->indexOf(widget);
            const Qt::Alignment alignment = layout->itemAt(index)->alignment();
            layout->setAlignment(widget, alignment & Qt::AlignHorizontal_Mask);
            if (auto *grid = qobject_cast<QGridLayout *>(layout)) {
                int row, column, rows, columns;
                grid->getItemPosition(index, &row, &column, &rows, &columns);
                if (rows == 1 && grid->rowStretch(row) == 0) {
                    grid->setRowStretch(row, 1);
                }
            }

            // Nested rows can also be top-aligned within their parent layout.
            for (auto *current = layout; current; current = qobject_cast<QLayout *>(current->parent())) {
                current->setAlignment(current->alignment() & Qt::AlignHorizontal_Mask);
                current->invalidate();
            }

            auto *column = qobject_cast<QVBoxLayout *>(layout);
            if (!column) {
                continue;
            }
            bool hasCaption = false;
            for (int index = 0; index < column->count(); ++index) {
                QWidget *sibling = column->itemAt(index)->widget();
                if (sibling && sibling->property("ribbonGroupTitle").toBool()) {
                    hasCaption = true;
                    break;
                }
            }
            if (hasCaption) {
                column->setStretchFactor(widget, 1);
                for (int index = 0; index < column->count(); ++index) {
                    if (column->itemAt(index)->spacerItem()) {
                        column->setStretch(index, 0);
                    }
                }
            }
        }
    }

    bool belongsToPage(QWidget *control) const
    {
        bool inScrollArea = false;
        for (QWidget *parent = control->parentWidget(); parent; parent = parent->parentWidget()) {
            if (parent->isWindow()) {
                return false;
            }
            if (parent == m_ribbon) {
                return inScrollArea;
            }
            inScrollArea |= qobject_cast<QScrollArea *>(parent) != nullptr;
        }
        return false;
    }

    void replace(QWidget *source)
    {
        QWidget *parent = source->parentWidget();
        QLayout *layout = parent ? parent->layout() : nullptr;
        if (!layout) {
            return;
        }
        const QString iconKey = QString::number(++m_nextIcon);
        auto *view = new QQuickWidget(m_engine, parent);
        view->setObjectName(source->objectName() + QStringLiteral("Quick"));
        view->setResizeMode(QQuickWidget::SizeRootObjectToView);
        view->setClearColor(parent->palette().color(QPalette::Window));
        view->setSizePolicy(source->sizePolicy());
        auto *context = new QQmlContext(m_engine->rootContext(), view);
        QUrl url;
        if (auto *button = qobject_cast<QAbstractButton *>(source)) {
            m_icons->buttons.insert(iconKey, button);
            context->setContextProperty(QStringLiteral("ribbonControl"), new RibbonControl(button, view, iconKey));
            url = QUrl(QStringLiteral("qrc:/calligra/words/widgets/RibbonControl.qml"));
        } else if (qobject_cast<QLineEdit *>(source)) {
            context->setContextProperty(QStringLiteral("ribbonControl"), new RibbonControl(source, view, iconKey));
            url = QUrl(QStringLiteral("qrc:/calligra/words/widgets/RibbonControl.qml"));
        } else if (auto *gallery = qobject_cast<QListWidget *>(source)) {
            context->setContextProperty(QStringLiteral("ribbonGallery"), new RibbonGallery(gallery, m_icons, iconKey, view));
            url = QUrl(QStringLiteral("qrc:/calligra/words/widgets/RibbonGallery.qml"));
        }
        auto *component = new QQmlComponent(m_engine, url, view);
        auto *root = qobject_cast<QQuickItem *>(component->create(context));
        if (!root) {
            m_icons->buttons.remove(iconKey);
            delete view;
            return;
        }
        view->setContent(url, component, root);
        const QPointer<QWidget> backing(source);
        const auto resize = [view, root, backing] {
            if (backing) {
                const int width = qMax(backing->minimumWidth(), qMax(backing->sizeHint().width(), qCeil(root->implicitWidth())));
                const QVariant compactHeight = root->property("minimumRibbonHeight");
                const int height = compactHeight.isValid() ? qCeil(compactHeight.toReal()) : qCeil(root->implicitHeight());
                view->setMinimumSize(width, height);
            }
        };
        connect(root, &QQuickItem::implicitWidthChanged, view, resize);
        connect(root, &QQuickItem::implicitHeightChanged, view, resize);
        resize();
        if (auto *item = layout->replaceWidget(source, view)) {
            delete item;
            source->setProperty("wordsQuickRibbonControl", true);
            source->setProperty("wordsQuickRibbonView", QVariant::fromValue(static_cast<QObject *>(view)));
            connect(view, &QObject::destroyed, source, [source] { source->setProperty("wordsQuickRibbonView", QVariant()); });
            source->hide();
            enableHeightExpansion(view);
            view->show();
            m_views.append(view);
            connect(view, &QObject::destroyed, this, [this, iconKey] { m_icons->buttons.remove(iconKey); });
        } else {
            m_icons->buttons.remove(iconKey);
            delete view;
        }
    }

    QWidget *m_ribbon;
    QQmlEngine *m_engine;
    RibbonIcons *m_icons;
    QList<QPointer<QQuickWidget>> m_views;
    int m_nextIcon = 0;
};
}

void installWordsQuickRibbon(QWidget *ribbon)
{
    new QuickRibbon(ribbon);
}

#include "KWQuickRibbon.moc"
