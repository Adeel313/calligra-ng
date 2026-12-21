// SPDX-License-Identifier: LGPL-2.0-or-later

#include "WordsHomeControls.h"

#include <KoRibbonIcons.h>
#include "StylesModel.h"

#include <KoParagraphStyle.h>
#include <KoStyleManager.h>
#include <QAction>
#include <QBrush>
#include <QComboBox>
#include <QEvent>
#include <QFont>
#include <QGridLayout>
#include <QMenu>
#include <QPointer>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QQuickItem>
#include <QQuickWidget>
#include <QToolButton>
#include <QVariantList>
#include <QWidgetAction>
#include <utility>

namespace
{
class HomeButton : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantMap state READ state NOTIFY changed)

public:
    HomeButton(QToolButton *button, QQuickWidget *view, int row, int column, int iconId)
        : QObject(view)
        , m_button(button)
        , m_view(view)
        , m_row(row)
        , m_column(column)
        , m_iconId(iconId)
    {
        button->installEventFilter(this);
        connect(button, &QToolButton::toggled, this, &HomeButton::changed);
        if (QAction *action = button->defaultAction()) {
            connect(action, &QAction::changed, this, [this] {
                ++m_iconRevision;
                Q_EMIT changed();
            });
        }
    }

    QVariantMap state() const
    {
        if (!m_button) {
            return {};
        }
        const bool hasIcon = !m_button->icon().isNull() && m_button->toolButtonStyle() != Qt::ToolButtonTextOnly;
        return {
            {QStringLiteral("row"), m_row},
            {QStringLiteral("column"), m_column},
            {QStringLiteral("text"), hasIcon ? QString() : m_button->text()},
            {QStringLiteral("label"), m_button->accessibleName().isEmpty() ? m_button->toolTip() : m_button->accessibleName()},
            {QStringLiteral("tooltip"), m_button->toolTip()},
            {QStringLiteral("icon"), hasIcon ? QStringLiteral("image://formatting/%1/%2").arg(m_iconId).arg(m_iconRevision) : QString()},
            {QStringLiteral("enabled"), m_button->isEnabled()},
            {QStringLiteral("visible"), !m_button->defaultAction() || m_button->defaultAction()->isVisible()},
            {QStringLiteral("checkable"), m_button->isCheckable()},
            {QStringLiteral("checked"), m_button->isChecked()},
            {QStringLiteral("hasMenu"), menu() != nullptr},
            {QStringLiteral("menuOnly"), m_button->popupMode() == QToolButton::InstantPopup},
        };
    }

    Q_INVOKABLE void activate()
    {
        if (m_button) {
            m_button->click();
        }
    }

    Q_INVOKABLE void openMenu(qreal x, qreal y)
    {
        if (QMenu *popup = menu()) {
            popup->popup(m_view->mapToGlobal(QPoint(qRound(x), qRound(y))));
        }
    }

Q_SIGNALS:
    void changed();

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() == QEvent::EnabledChange) {
            Q_EMIT changed();
        }
        return QObject::eventFilter(object, event);
    }

private:
    QMenu *menu() const
    {
        if (!m_button) {
            return nullptr;
        }
        if (QMenu *popup = m_button->menu()) {
            return popup;
        }
        return m_button->defaultAction() ? m_button->defaultAction()->menu() : nullptr;
    }

    QPointer<QToolButton> m_button;
    QQuickWidget *m_view;
    int m_row;
    int m_column;
    int m_iconId;
    int m_iconRevision = 0;
};

class FormattingIcons : public QQuickImageProvider
{
public:
    FormattingIcons()
        : QQuickImageProvider(QQuickImageProvider::Pixmap)
    {
    }

    QPixmap requestPixmap(const QString &id, QSize *size, const QSize &requested) override
    {
        bool valid = false;
        const int index = id.section(QLatin1Char('/'), 0, 0).toInt(&valid);
        if (!valid || index < 0 || index >= buttons.size() || !buttons[index]) {
            return {};
        }
        const QPixmap icon = KoRibbonIcons::fitArtwork(buttons[index]->icon(), requested.isEmpty() ? QSize(23, 23) : requested);
        if (size) {
            *size = icon.size();
        }
        return icon;
    }

    QList<QPointer<QToolButton>> buttons;
};

QQuickWidget *createView(QWidget *panel);
bool loadView(QQuickWidget *view, const QString &name, bool fillsHeight = false);

class HomeFont : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QStringList items READ items NOTIFY itemsChanged)
    Q_PROPERTY(QString currentText READ currentText NOTIFY changed)
    Q_PROPERTY(bool enabled READ enabled NOTIFY changed)
    Q_PROPERTY(QString label READ label CONSTANT)

public:
    HomeFont(const HomeFontPicker &picker, QQuickWidget *view)
        : QObject(view)
        , m_combo(picker.combo)
        , m_label(picker.label)
        , m_apply(picker.apply)
        , m_view(view)
    {
        picker.combo->installEventFilter(this);
        connect(picker.combo, &QComboBox::currentTextChanged, this, &HomeFont::changed);
        auto *model = picker.combo->model();
        connect(model, &QAbstractItemModel::modelReset, this, &HomeFont::itemsChanged);
        connect(model, &QAbstractItemModel::rowsInserted, this, &HomeFont::itemsChanged);
        connect(model, &QAbstractItemModel::rowsRemoved, this, &HomeFont::itemsChanged);
        connect(model, &QAbstractItemModel::dataChanged, this, &HomeFont::itemsChanged);
    }

    QStringList items() const
    {
        QStringList values;
        if (m_combo) {
            values.reserve(m_combo->count());
            for (int index = 0; index < m_combo->count(); ++index) {
                values.append(m_combo->itemText(index));
            }
        }
        return values;
    }

    QString currentText() const { return m_combo ? m_combo->currentText() : QString(); }
    bool enabled() const { return m_combo && m_combo->isEnabled(); }
    QString label() const { return m_label; }

    Q_INVOKABLE void apply(const QString &value)
    {
        closeMenu();
        if (enabled() && !value.trimmed().isEmpty()) {
            m_apply(value.trimmed());
        }
        Q_EMIT changed();
    }

    Q_INVOKABLE void openMenu(qreal x, qreal y, qreal width)
    {
        if (!enabled()) {
            return;
        }
        if (!m_menu) {
            auto *menu = new QMenu(m_view);
            auto *popup = createView(menu);
            popup->rootContext()->setContextProperty(QStringLiteral("fontChoices"), this);
            if (!loadView(popup, QStringLiteral("HomeFontChoices.qml"))) {
                delete menu;
                return;
            }
            auto *content = new QWidgetAction(menu);
            content->setDefaultWidget(popup);
            menu->addAction(content);
            m_menu = menu;
            m_popup = popup;
        }
        m_popup->setFixedWidth(qMax(m_popup->minimumSizeHint().width(), qCeil(width)));
        m_menu->popup(m_view->mapToGlobal(QPoint(qRound(x), qRound(y))));
        m_popup->setFocus(Qt::PopupFocusReason);
        Q_EMIT opened();
    }

    Q_INVOKABLE void closeMenu()
    {
        if (m_menu && m_menu->isVisible()) {
            m_menu->close();
        }
    }

Q_SIGNALS:
    void changed();
    void itemsChanged();
    void opened();

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() == QEvent::EnabledChange) {
            Q_EMIT changed();
        }
        return QObject::eventFilter(object, event);
    }

private:
    QPointer<QComboBox> m_combo;
    QString m_label;
    std::function<void(const QString &)> m_apply;
    QQuickWidget *m_view;
    QPointer<QMenu> m_menu;
    QPointer<QQuickWidget> m_popup;
};

class HomeStyles : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList styles READ styles NOTIFY stylesChanged)
    Q_PROPERTY(int selectedStyle MEMBER selectedStyle NOTIFY selectedStyleChanged)
    Q_PROPERTY(QAction *manageAction READ manageAction CONSTANT)

public:
    HomeStyles(StylesModel *model, std::function<KoStyleManager *()> manager,
               std::function<void(const QModelIndex &)> apply, QAction *manage, QQuickWidget *view)
        : QObject(view)
        , m_model(model)
        , m_manager(std::move(manager))
        , m_apply(std::move(apply))
        , m_manageAction(manage)
        , m_view(view)
    {
        connect(model, &QAbstractItemModel::modelReset, this, &HomeStyles::stylesChanged);
        connect(model, &QAbstractItemModel::rowsInserted, this, &HomeStyles::stylesChanged);
        connect(model, &QAbstractItemModel::rowsRemoved, this, &HomeStyles::stylesChanged);
        connect(model, &QAbstractItemModel::rowsMoved, this, &HomeStyles::stylesChanged);
        connect(model, &QAbstractItemModel::dataChanged, this, &HomeStyles::stylesChanged);
        connect(model, &QAbstractItemModel::layoutChanged, this, &HomeStyles::stylesChanged);
    }

    QVariantList styles() const
    {
        QVariantList list;
        const auto *manager = m_model ? m_manager() : nullptr;
        if (!manager) {
            return list;
        }
        for (int row = 0; row < m_model->rowCount(QModelIndex()); ++row) {
            const QModelIndex index = m_model->index(row, 0);
            const int id = int(index.internalId());
            const auto *style = manager->paragraphStyle(id);
            if (!style || style->name().trimmed().startsWith(QLatin1String("Bibliography"), Qt::CaseInsensitive)) {
                continue;
            }
            QFont preview = style->font();
            preview.setPointSizeF(qBound(11.0, preview.pointSizeF() > 0 ? preview.pointSizeF() : 12.0, 20.0));
            const QBrush foreground = style->foreground();
            list.append(QVariantMap{
                {QStringLiteral("id"), id},
                {QStringLiteral("name"), style->name()},
                {QStringLiteral("preview"), preview},
                {QStringLiteral("foreground"), foreground.color()},
                {QStringLiteral("hasForeground"), foreground.style() != Qt::NoBrush && foreground.color().isValid()},
            });
        }
        return list;
    }

    Q_INVOKABLE void activate(int id)
    {
        closeMenu();
        if (const auto *manager = m_model ? m_manager() : nullptr) {
            const auto *style = manager->paragraphStyle(id);
            if (style) {
                m_apply(m_model->indexOf(style));
            }
        }
    }

    Q_INVOKABLE void openMenu(qreal x, qreal y);
    Q_INVOKABLE void openManager()
    {
        closeMenu();
        if (m_manageAction) {
            m_manageAction->trigger();
        }
    }

    QAction *manageAction() const { return m_manageAction; }

    int selectedStyle = -1;

Q_SIGNALS:
    void stylesChanged();
    void selectedStyleChanged();

private:
    void closeMenu()
    {
        if (m_menu && m_menu->isVisible()) {
            m_menu->close();
        }
    }

    QPointer<StylesModel> m_model;
    std::function<KoStyleManager *()> m_manager;
    std::function<void(const QModelIndex &)> m_apply;
    QPointer<QAction> m_manageAction;
    QQuickWidget *m_view;
    QPointer<QMenu> m_menu;
};

QQuickWidget *createView(QWidget *panel)
{
    auto *view = new QQuickWidget(panel);
    view->setResizeMode(QQuickWidget::SizeRootObjectToView);
    view->setClearColor(panel->palette().color(QPalette::Window));
    return view;
}

bool loadView(QQuickWidget *view, const QString &name, bool fillsHeight)
{
    view->setSource(QUrl(QStringLiteral("qrc:/calligra/textshape/dialogs/") + name));
    if (view->status() != QQuickWidget::Ready) {
        delete view;
        return false;
    }
    auto *root = view->rootObject();
    if (fillsHeight) {
        view->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    }
    const auto resize = [view, root, fillsHeight] {
        if (fillsHeight) {
            view->setMinimumHeight(qCeil(root->implicitHeight()));
        } else {
            view->setFixedHeight(qCeil(root->implicitHeight()));
        }
        const QVariant minimumWidth = root->property("minimumRibbonWidth");
        view->setMinimumWidth(minimumWidth.isValid() ? minimumWidth.toInt() : qCeil(root->implicitWidth()));
    };
    QObject::connect(root, &QQuickItem::implicitWidthChanged, view, resize);
    QObject::connect(root, &QQuickItem::implicitHeightChanged, view, resize);
    resize();
    return true;
}

void HomeStyles::openMenu(qreal x, qreal y)
{
    if (!m_menu) {
        auto *menu = new QMenu(m_view);
        auto *popup = createView(menu);
        popup->rootContext()->setContextProperty(QStringLiteral("styleGallery"), this);
        if (!loadView(popup, QStringLiteral("HomeAllStyles.qml"))) {
            delete menu;
            return;
        }
        auto *content = new QWidgetAction(menu);
        content->setDefaultWidget(popup);
        menu->addAction(content);
        m_menu = menu;
    }
    m_menu->popup(m_view->mapToGlobal(QPoint(qRound(x), qRound(y))));
}
}

void installWordsHomeFormatting(QWidget *panel, QGridLayout *grid, const HomeFontPicker &family, const HomeFontPicker &size)
{
    auto *view = createView(panel);
    view->setObjectName(panel->objectName() + QStringLiteral("Quick"));
    auto *icons = new FormattingIcons;
    view->engine()->addImageProvider(QStringLiteral("formatting"), icons);
    QVariantList buttons;
    QList<QWidget *> oldControls;
    for (int index = 0; index < grid->count(); ++index) {
        QWidget *control = grid->itemAt(index)->widget();
        if (!control) {
            continue;
        }
        if (auto *button = qobject_cast<QToolButton *>(control)) {
            int row, column, rowSpan, columnSpan;
            grid->getItemPosition(index, &row, &column, &rowSpan, &columnSpan);
            auto *adapter = new HomeButton(button, view, row, column, icons->buttons.size());
            buttons.append(QVariant::fromValue(static_cast<QObject *>(adapter)));
            icons->buttons.append(button);
        }
        oldControls.append(control);
    }
    QQmlContext *context = view->rootContext();
    context->setContextProperty(QStringLiteral("formattingButtons"), buttons);
    context->setContextProperty(QStringLiteral("fontFamilyPicker"), family.combo ? new HomeFont(family, view) : nullptr);
    context->setContextProperty(QStringLiteral("fontSizePicker"), size.combo ? new HomeFont(size, view) : nullptr);
    if (!loadView(view, QStringLiteral("HomeFormatting.qml"), true)) {
        return;
    }
    for (QWidget *control : std::as_const(oldControls)) {
        grid->removeWidget(control);
        control->hide();
    }
    grid->addWidget(view, 0, 0, grid->rowCount(), grid->columnCount());
    panel->setMinimumWidth(view->minimumWidth());
    panel->setProperty("ribbonFillHeight", true);
    panel->setSizePolicy(panel->sizePolicy().horizontalPolicy(), QSizePolicy::Expanding);
}

bool installWordsHomeStyles(QWidget *panel, StylesModel *model, const std::function<KoStyleManager *()> &manager,
                           const std::function<void(const QModelIndex &)> &apply, QAction *manageAction)
{
    auto *view = createView(panel);
    view->setObjectName(QStringLiteral("ribbonStyleGalleryQuick"));
    view->rootContext()->setContextProperty(QStringLiteral("styleGallery"), new HomeStyles(model, manager, apply, manageAction, view));
    if (!loadView(view, QStringLiteral("HomeStyles.qml"), true)) {
        return false;
    }
    auto *layout = new QHBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(view);
    panel->setProperty("ribbonFillHeight", true);
    panel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    view->setMaximumWidth(560);
    return true;
}

void setWordsHomeSelectedStyle(QWidget *panel, int styleId)
{
    if (auto *gallery = panel ? panel->findChild<HomeStyles *>() : nullptr) {
        gallery->setProperty("selectedStyle", styleId);
    }
}

#include "WordsHomeControls.moc"
