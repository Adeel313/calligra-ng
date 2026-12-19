/* This file is part of the KDE project
   SPDX-FileCopyrightText: 1998, 1999 Reginald Stadlbauer <reggie@kde.org>

   SPDX-License-Identifier: LGPL-2.0-or-later
*/

#include <KWAboutData.h>
#include <KWDocument.h>

#include <KoApplication.h>

#include <KColorSchemeManager>
#include <KConfigGroup>
#include <KSharedConfig>
#include <kcolorscheme_version.h>

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QLibraryInfo>
#include <QLoggingCategory>
#include <QQuickStyle>
#include <QStyle>
#include <QStyleFactory>

#ifdef Q_OS_WIN
#include <BreezeIcons>
#include <QIcon>
#endif

static QStringList installedQuickStyles()
{
    const QStringList importPaths{
        QLibraryInfo::path(QLibraryInfo::QmlImportsPath),
        QCoreApplication::applicationDirPath(),
        QStringLiteral(":/qt/qml"),
        QStringLiteral(":/qt-project.org/imports"),
    };
    QStringList styles;
    for (const QString &style : {QStringLiteral("Basic"), QStringLiteral("FluentWinUI3"), QStringLiteral("Fusion"),
                                 QStringLiteral("Imagine"), QStringLiteral("Material"), QStringLiteral("Universal"),
                                 QStringLiteral("Windows"), QStringLiteral("macOS"), QStringLiteral("iOS")}) {
        for (const QString &path : importPaths) {
            if (QFile::exists(QDir(path).filePath(QStringLiteral("QtQuick/Controls/%1/qmldir").arg(style)))) {
                styles.append(style);
                break;
            }
        }
    }
    return styles;
}

int main(int argc, char **argv)
{
    /**
     * Disable debug output by default, only log warnings.
     * Debug logs can be controlled by the environment variable QT_LOGGING_RULES.
     *
     * For example, to get full debug output, run the following:
     * QT_LOGGING_RULES="calligra.*=true" calligrawords
     *
     * See: http://doc.qt.io/qt-5/qloggingcategory.html
     */
    QLoggingCategory::setFilterRules(
        "calligra.*.debug=false\n"
        "calligra.*.warning=true");

    KoApplication app(WORDS_MIME_TYPE, QStringLiteral("org.kde.calligra.words"), newWordsAboutData, argc, argv);
    KLocalizedString::setApplicationDomain("calligrawords");

    const auto appearance = KSharedConfig::openConfig()->group("WordsAppearance");
    const QStringList quickStyles = installedQuickStyles();
    app.setProperty("wordsQtQuickStyles", quickStyles);
    if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE")) {
        const QString style = appearance.readEntry("QtQuickStyle", QString());
        if (quickStyles.contains(style)) {
            QQuickStyle::setStyle(style);
        }
#ifdef Q_OS_WIN
        else {
            QQuickStyle::setStyle(QStringLiteral("Windows"));
        }
#endif
    }
#ifdef Q_OS_WIN
    BreezeIcons::initIcons();
    const QDir iconsDir(app.applicationDirPath() + QStringLiteral("/icons"));
    QStringList themes{QStringLiteral("breeze")};
    for (const QString &theme : {QStringLiteral("oxygen"), QStringLiteral("Papirus"), QStringLiteral("Qogir")}) {
        if (iconsDir.exists(theme + QStringLiteral("/index.theme"))) {
            themes.append(theme);
        }
    }
    QStringList searchPaths = QIcon::themeSearchPaths();
    searchPaths.prepend(iconsDir.absolutePath());
    QIcon::setThemeSearchPaths(searchPaths);
    const QString selectedTheme = appearance.readEntry("IconTheme", QStringLiteral("breeze"));
    QIcon::setFallbackThemeName(QStringLiteral("breeze"));
    QIcon::setThemeName(themes.contains(selectedTheme) ? selectedTheme : themes.first());
    app.setProperty("wordsIconThemes", themes);
    app.setProperty("useDesktopRibbonIcons", true);
#endif

    // Prefer the Windows 11 widget style when Qt provides it.
    if (qEnvironmentVariableIsEmpty("QT_STYLE_OVERRIDE")) {
#ifdef Q_OS_WIN
        QApplication::setStyle(QStringLiteral("windows11"));
#else
        const QString currentStyle = QApplication::style()->objectName();
        const bool themedStyle = currentStyle.isEmpty() || currentStyle.compare(QLatin1String("fusion"), Qt::CaseInsensitive) == 0;
        if (themedStyle) {
            for (const QString &key : QStyleFactory::keys()) {
                if (key.compare(QLatin1String("breeze"), Qt::CaseInsensitive) == 0) {
                    QApplication::setStyle(key);
                    break;
                }
            }
        }
#endif
    }

    app.setProperty("wordsDefaultQtStyle", QApplication::style()->objectName());
    if (qEnvironmentVariableIsEmpty("QT_STYLE_OVERRIDE")) {
        const QString style = appearance.readEntry("QtStyle", QString());
        if (!style.isEmpty()) {
            QApplication::setStyle(style);
        }
    }

#if KCOLORSCHEME_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    KColorSchemeManager::instance();
#endif

    if (!app.start()) {
        return 1;
    }

    return KoApplication::exec();
}
