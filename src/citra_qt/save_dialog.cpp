// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <QButtonGroup>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>
#include "citra_qt/save_dialog.h"

namespace {

QString GetDescription(const Core::SaveSource& source) {
    using Type = Core::SaveSource::Type;
    const QString name = QString::fromStdString(source.game_name);
    if (source.time == 0) {
        switch (source.type) {
        case Type::Shared:
            return SaveDialog::tr("Continue with the existing save");
        case Type::OtherGame:
            return SaveDialog::tr("Copy the save of the other game \"%1\"").arg(name);
        case Type::NextToGame:
            return SaveDialog::tr("Copy the .sav file next to the game");
        }
    }
    const QString time = QLocale().toString(
        QDateTime::fromSecsSinceEpoch(static_cast<qint64>(source.time)), QLocale::ShortFormat);
    switch (source.type) {
    case Type::Shared:
        return SaveDialog::tr("Continue with the existing save (%1)").arg(time);
    case Type::OtherGame:
        return SaveDialog::tr("Copy the save of the other game \"%1\" (%2)").arg(name, time);
    case Type::NextToGame:
        return SaveDialog::tr("Copy the .sav file next to the game (%1)").arg(time);
    }
    return {};
}

} // Anonymous namespace

SaveDialog::SaveDialog(QWidget* parent, const QString& game_name,
                       std::vector<Core::SaveSource> sources_)
    : QDialog(parent), sources{std::move(sources_)}, choices{new QButtonGroup(this)} {
    setWindowTitle(tr("Choose a Save"));
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);

    auto* text =
        new QLabel(tr("Each game has its own save, even when two games have the same name.\n\n"
                      "\"%1\" has no save of its own yet. What should it start with?")
                       .arg(game_name));
    text->setTextFormat(Qt::PlainText);
    text->setWordWrap(true);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(text);
    layout->addSpacing(8);

    const auto add_choice = [this, layout](const QString& description) {
        // An ampersand in the name of a game is not a shortcut.
        auto* button =
            new QRadioButton(QString(description).replace(QLatin1Char{'&'}, QStringLiteral("&&")));
        choices->addButton(button, static_cast<int>(choices->buttons().size()));
        layout->addWidget(button);
    };
    for (const auto& source : sources) {
        add_choice(GetDescription(source));
    }
    add_choice(tr("New game"));

    // No choice is more likely than the others, and the question does not come back.
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto* ok_button = buttons->button(QDialogButtonBox::Ok);
    ok_button->setEnabled(false);
    connect(choices, &QButtonGroup::idClicked, ok_button,
            [ok_button] { ok_button->setEnabled(true); });
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addSpacing(8);
    layout->addWidget(buttons);
}

SaveDialog::~SaveDialog() = default;

std::optional<Core::SaveSource> SaveDialog::GetSource() const {
    const auto index = static_cast<std::size_t>(choices->checkedId());
    return index < sources.size() ? std::make_optional(sources[index]) : std::nullopt;
}
