// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include "common/scm_rev.h"
#include "ios/app.h"

namespace {

constexpr NSInteger SOURCE_CODE_ROW = 2;

struct Choice {
    NSString* label;
    NSInteger value;
};

struct Setting {
    NSString* key;
    NSString* title;
    /// Empty for a switch.
    std::vector<Choice> choices;
};

std::vector<Setting> MakeSettings() {
    using Settings::LayoutOption;
    using Settings::ScreenUpscaler;
    return {
        {@"resolution",
         Localized(@"Résolution", @"Resolution"),
         {{Localized(@"x1 (console)", @"x1 (console)"), 1}, {@"x2", 2}, {@"x3", 3}, {@"x4", 4}}},
        {@"layout",
         Localized(@"Écrans en paysage", @"Landscape screens"),
         {{Localized(@"Grand et petit", @"Large and small"),
           static_cast<NSInteger>(LayoutOption::LargeScreen)},
          {Localized(@"Côte à côte", @"Side by side"),
           static_cast<NSInteger>(LayoutOption::SideScreen)},
          {Localized(@"L'un sur l'autre", @"One above the other"),
           static_cast<NSInteger>(LayoutOption::Default)},
          {Localized(@"Un seul", @"Only one"),
           static_cast<NSInteger>(LayoutOption::SingleScreen)}}},
        {@"cpuClock",
         Localized(@"Vitesse du processeur émulé", @"Emulated processor speed"),
         {{Localized(@"50 % (plus fluide)", @"50% (smoother)"), 50},
          {@"75 %", 75},
          {Localized(@"100 % (console)", @"100% (console)"), 100},
          {@"150 %", 150}}},
        {@"sound", Localized(@"Son", @"Sound"), {}},
        {@"new3ds", Localized(@"Mode New 3DS", @"New 3DS mode"), {}},
        {@"linearFiltering", Localized(@"Image lissée", @"Smooth picture"), {}},
        {@"screenUpscaler",
         Localized(@"Agrandissement de l'image", @"Picture upscaling"),
         {{Localized(@"Normal", @"Normal"), static_cast<NSInteger>(ScreenUpscaler::None)},
          {@"AMD FSR 1.0", static_cast<NSInteger>(ScreenUpscaler::FSR)},
          {@"NVIDIA Image Scaling", static_cast<NSInteger>(ScreenUpscaler::NIS)}}},
        {@"asyncShaders",
         Localized(@"Moins de saccades (effets affichés plus tard)",
                   @"Less stutter (effects show later)"),
         {}},
        {@"showSpeed", Localized(@"Afficher la vitesse", @"Show the speed"), {}},
    };
}

} // Anonymous namespace

@implementation SettingsViewController {
    std::vector<Setting> _settings;
}

- (void)viewDidLoad {
    [super viewDidLoad];
    self.title = Localized(@"Réglages", @"Settings");
    self.navigationItem.largeTitleDisplayMode = UINavigationItemLargeTitleDisplayModeNever;
    _settings = MakeSettings();
    LoadOptions(); // Registers the default values.
}

- (NSInteger)numberOfSectionsInTableView:(UITableView*)tableView {
    return 2;
}

- (NSInteger)tableView:(UITableView*)tableView numberOfRowsInSection:(NSInteger)section {
    return section == 0 ? static_cast<NSInteger>(_settings.size()) : 3;
}

- (NSString*)tableView:(UITableView*)tableView titleForFooterInSection:(NSInteger)section {
    if (section == 0) {
        return Localized(@"Les réglages s'appliquent au prochain lancement d'un jeu.",
                         @"Settings apply the next time a game starts.");
    }
    return Localized(@"Z Emu est un logiciel libre (GPLv3), basé sur Azahar et Citra.",
                     @"Z Emu is free software (GPLv3), based on Azahar and Citra.");
}

- (UITableViewCell*)tableView:(UITableView*)tableView
        cellForRowAtIndexPath:(NSIndexPath*)indexPath {
    UITableViewCell* cell = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleValue1
                                                   reuseIdentifier:nil];
    cell.textLabel.numberOfLines = 0;
    if (indexPath.section == 1) {
        if (indexPath.row == SOURCE_CODE_ROW) {
            cell.textLabel.text = Localized(@"Code source", @"Source code");
            cell.accessoryType = UITableViewCellAccessoryDisclosureIndicator;
            return cell;
        }
        cell.selectionStyle = UITableViewCellSelectionStyleNone;
        if (indexPath.row == 0) {
            cell.textLabel.text = @"Version";
            cell.detailTextLabel.text = @(Common::g_scm_desc);
        } else {
            cell.textLabel.text = Localized(@"Mode rapide (JIT)", @"Fast mode (JIT)");
            cell.detailTextLabel.text = IsJitAvailable()
                                            ? Localized(@"Actif", @"On")
                                            : Localized(@"Bloqué par iOS", @"Blocked by iOS");
        }
        return cell;
    }

    const auto& setting = _settings[indexPath.row];
    cell.textLabel.text = setting.title;
    NSUserDefaults* defaults = NSUserDefaults.standardUserDefaults;
    if (setting.choices.empty()) {
        UISwitch* control = [[UISwitch alloc] init];
        control.on = [defaults boolForKey:setting.key];
        control.tag = indexPath.row;
        [control addTarget:self
                      action:@selector(switchChanged:)
            forControlEvents:UIControlEventValueChanged];
        cell.accessoryView = control;
        cell.selectionStyle = UITableViewCellSelectionStyleNone;
        return cell;
    }
    const NSInteger value = [defaults integerForKey:setting.key];
    for (const auto& choice : setting.choices) {
        if (choice.value == value) {
            cell.detailTextLabel.text = choice.label;
        }
    }
    cell.accessoryType = UITableViewCellAccessoryDisclosureIndicator;
    return cell;
}

- (void)switchChanged:(UISwitch*)control {
    [NSUserDefaults.standardUserDefaults setBool:control.on forKey:_settings[control.tag].key];
}

- (void)tableView:(UITableView*)tableView didSelectRowAtIndexPath:(NSIndexPath*)indexPath {
    [tableView deselectRowAtIndexPath:indexPath animated:YES];
    if (indexPath.section == 1) {
        if (indexPath.row == SOURCE_CODE_ROW) {
            [UIApplication.sharedApplication
                          openURL:[NSURL URLWithString:@"https://github.com/Zaylegaming/z-emu"]
                          options:@{}
                completionHandler:nil];
        }
        return;
    }
    if (_settings[indexPath.row].choices.empty()) {
        return;
    }
    const auto& setting = _settings[indexPath.row];
    UIAlertController* sheet =
        [UIAlertController alertControllerWithTitle:setting.title
                                            message:nil
                                     preferredStyle:UIAlertControllerStyleActionSheet];
    NSString* key = setting.key;
    for (const auto& choice : setting.choices) {
        const NSInteger value = choice.value;
        [sheet addAction:[UIAlertAction actionWithTitle:choice.label
                                                  style:UIAlertActionStyleDefault
                                                handler:^(UIAlertAction*) {
                                                  [NSUserDefaults.standardUserDefaults
                                                      setInteger:value
                                                          forKey:key];
                                                  [self.tableView reloadData];
                                                }]];
    }
    [sheet addAction:[UIAlertAction actionWithTitle:Localized(@"Annuler", @"Cancel")
                                              style:UIAlertActionStyleCancel
                                            handler:nil]];
    UITableViewCell* cell = [tableView cellForRowAtIndexPath:indexPath];
    sheet.popoverPresentationController.sourceView = cell;
    sheet.popoverPresentationController.sourceRect = cell.bounds;
    [self presentViewController:sheet animated:YES completion:nil];
}

@end
