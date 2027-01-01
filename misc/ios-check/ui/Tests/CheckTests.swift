// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

import XCTest

/// Uses the app like a person: it must be installed, with the programs of this folder.
final class CheckTests: XCTestCase {
    private let app = XCUIApplication(bundleIdentifier: "org.z-emu.zemu")

    override func setUp() {
        continueAfterFailure = false
    }

    private func launch(_ arguments: [String]) {
        XCUIDevice.shared.orientation = .portrait
        app.launchArguments = ["-AppleLanguages", "(fr)", "-sound", "NO", "-flushLog", "YES"] + arguments
        // See run.sh.
        app.launchEnvironment = ["MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS": "0"]
        app.launch()
    }

    private func keepPicture(_ name: String) {
        let picture = XCTAttachment(screenshot: XCUIScreen.main.screenshot())
        picture.name = name
        picture.lifetime = .keepAlways
        add(picture)
    }

    private func wait(_ seconds: TimeInterval) {
        Thread.sleep(forTimeInterval: seconds)
    }

    private func openMenu(_ item: String) {
        app.buttons["Menu"].tap()
        let button = app.buttons[item]
        XCTAssertTrue(button.waitForExistence(timeout: 5))
        button.tap()
    }

    /// Presses the A button in portrait. The place matches controls_view.mm.
    private func pressA() {
        let size = app.windows.firstMatch.frame.size
        let unit = min(size.width / 7.2, 64)
        let bottomInset: CGFloat = 34
        let x = size.width - unit * 0.78
        let y = size.height - bottomInset - 6 - unit * 2.17
        app.coordinate(withNormalizedOffset: .zero)
            .withOffset(CGVector(dx: x, dy: y))
            .press(forDuration: 0.3)
    }

    func test1Game() {
        launch(["-showSpeed", "YES", "-game", "lenny.3dsx"])
        XCTAssertTrue(app.buttons["Menu"].waitForExistence(timeout: 20))
        wait(8)
        keepPicture("game-portrait")

        XCUIDevice.shared.orientation = .landscapeLeft
        wait(4)
        keepPicture("game-landscape")
        app.buttons["Menu"].tap()
        wait(2)
        keepPicture("menu-landscape")
        app.buttons["Disposition des écrans"].tap()
        XCTAssertTrue(app.buttons["Côte à côte"].waitForExistence(timeout: 5))
        app.buttons["Côte à côte"].tap()
        wait(2)
        keepPicture("side-by-side")

        XCUIDevice.shared.orientation = .portrait
        wait(3)
        openMenu("Sauvegarde rapide")
        XCTAssertTrue(app.buttons["1 : vide"].waitForExistence(timeout: 5))
        app.buttons["1 : vide"].tap()
        wait(3)
        openMenu("Charger une sauvegarde rapide")
        wait(1)
        keepPicture("load-menu")
        let state = app.buttons.matching(NSPredicate(format: "label BEGINSWITH '1 : '")).firstMatch
        XCTAssertTrue(state.isEnabled)
        state.tap()
        wait(4)
        keepPicture("after-load")
        XCTAssertFalse(app.alerts.firstMatch.exists)

        // Leaving the app must pause the game, and coming back must resume it.
        XCUIDevice.shared.press(.home)
        wait(3)
        app.activate()
        wait(4)
        keepPicture("after-background")

        openMenu("Quitter le jeu")
        XCTAssertTrue(app.staticTexts["lenny"].waitForExistence(timeout: 10))
        // Starting again must work too.
        app.staticTexts["lenny"].tap()
        wait(6)
        keepPicture("second-start")
        XCTAssertEqual(app.state, .runningForeground)
    }

    func test2Keyboard() {
        launch(["-game", "keyboard.3dsx"])
        XCTAssertTrue(app.buttons["Menu"].waitForExistence(timeout: 20))
        wait(6)
        pressA()
        let field = app.alerts.textFields.firstMatch
        XCTAssertTrue(field.waitForExistence(timeout: 10))
        field.typeText("Bonjour Zayle")
        keepPicture("keyboard")
        app.alerts.buttons["Do It"].tap()
        wait(3)
        keepPicture("keyboard-result")
    }

    func test3Settings() {
        launch([])
        XCTAssertTrue(app.buttons["Réglages"].waitForExistence(timeout: 20))
        app.buttons["Réglages"].tap()
        wait(2)
        keepPicture("settings")
        app.staticTexts["Résolution"].tap()
        wait(1)
        keepPicture("settings-choice")
    }
}
