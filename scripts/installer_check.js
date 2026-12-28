// The installation check of the FMLUME installer (scripts/package.sh puts this text into the installer; docs/DECISIONS.md D-094).
// Installer runs fmlumeInstallationCheck() before it installs anything. The check only reads. It refuses, and nothing is
// installed or changed, when one of the three places FMLUME installs to holds something that is not FMLUME:
//   - a bundle with another bundle identifier (another product that happens to have the same name), or
//   - something that is not a bundle at all (a plain folder or a file with that name).
// Without the check, Installer replaces whatever has that name. An installed FMLUME (any version) and an empty place are fine.
// @NAME@ and @BUNDLE_ID@ are filled in by scripts/package.sh. Tests: scripts/test_installer_check.sh.
var FMLUME_NAME = "@NAME@";
var FMLUME_BUNDLE_ID = "@BUNDLE_ID@";
var FMLUME_PLACES = [
    "/Library/Audio/Plug-Ins/VST3/" + FMLUME_NAME + ".vst3",
    "/Library/Audio/Plug-Ins/Components/" + FMLUME_NAME + ".component",
    "/Applications/" + FMLUME_NAME + ".app"
];

// Returns null when the installation may go on, otherwise { title, message }.
// existsAtPath(path) -> bool; bundleAtPath(path) -> the bundle's Info.plist values, or null when it is not a bundle.
function fmlumeInstallProblem(places, existsAtPath, bundleAtPath) {
    for (var i = 0; i < places.length; i++) {
        if (!existsAtPath(places[i])) continue;
        var info = bundleAtPath(places[i]);
        var found = info && info.CFBundleIdentifier ? String(info.CFBundleIdentifier) : "";
        if (found === FMLUME_BUNDLE_ID) continue;
        return {
            title: "Something that is not " + FMLUME_NAME + " is in the way",
            message: places[i] + " exists, but it is not " + FMLUME_NAME +
                     (found === "" ? " (it has no bundle identifier)" : " (its identifier is " + found + ")") +
                     ". Installing would replace it, so nothing was installed or changed. " +
                     "Move it somewhere else or rename it, then run this installer again."
        };
    }
    return null;
}

// The entry point named in <installation-check script="fmlumeInstallationCheck()"/>.
function fmlumeInstallationCheck() {
    var problem = fmlumeInstallProblem(FMLUME_PLACES,
                                       function (path) { return system.files.fileExistsAtPath(path); },
                                       function (path) { return system.files.bundleAtPath(path); });
    if (problem === null) return true;
    my.result.title = problem.title;
    my.result.message = problem.message;
    my.result.type = "Fatal";
    return false;
}
