#include "KitFiles.h"
#include <algorithm>
#include <map>

namespace ui
{
namespace
{
    constexpr const char* kitWildcard = "*.mskit";
    const juce::String dots = juce::String::charToString(0x2026);
    juce::String countOf(int n, const char* what) { return juce::String(n) + " " + what + (n == 1 ? "" : "s"); }

    // Also of a path from another system.
    juce::StringArray stepsOf(const juce::String& path) { return juce::StringArray::fromTokens(path.toLowerCase().replaceCharacter('\\', '/'), "/", {}); }
    juce::String nameOf(const juce::String& path) { return path.replaceCharacter('\\', '/').fromLastOccurrenceOf("/", false, false); }
}

// Goes through a folder and everything in it for files with the wanted names.
class KitFiles::Search final : public juce::Thread
{
public:
    Search(const juce::File& f, const juce::StringArray& paths) : juce::Thread("Missing samples"), folder(f)
    {
        for (const auto& path : paths) found[nameOf(path).toLowerCase()];
        if (!startThread()) run();
    }
    ~Search() override { signalThreadShouldExit(); waitForThreadToExit(-1); }

    void run() override
    {
        for (const auto& entry : juce::RangedDirectoryIterator(folder, true, "*", juce::File::findFiles, juce::File::FollowSymlinks::no))
        {
            if (threadShouldExit()) return;
            ++looked;
            const auto file = entry.getFile();
            if (const auto it = found.find(file.getFileName().toLowerCase()); it != found.end()) it->second.add(file);
        }
        finished.store(true);
    }

    const juce::File folder;
    std::map<juce::String, juce::Array<juce::File>> found; // by name; read it when finished
    std::atomic<int> looked { 0 };
    std::atomic<bool> finished { false };
};

KitFiles::KitFiles(Processor& p, Sounds& s, Strip& t) : processor(p), sounds(s), strip(t) {}
KitFiles::~KitFiles() = default;

juce::String KitFiles::name() const
{
    const auto file = processor.getKitFile();
    return file == juce::File() ? juce::String("Untitled kit") : file.getFileNameWithoutExtension();
}

juce::StringArray KitFiles::missingPaths() const
{
    juce::StringArray paths;
    for (int i = 0; i < Processor::numSlots; ++i) if (processor.isSampleMissing(i)) paths.addIfNotAlreadyThere(processor.getSamplePath(i));
    return paths;
}

void KitFiles::update()
{
    missingCount = 0;
    for (int i = 0; i < Processor::numSlots; ++i) missingCount += processor.isSampleMissing(i);

    // Comparing takes a moment, so it is done about once a second and never during a drag.
    const auto file = processor.getKitFile();
    if (file != comparedFile) untilCompared = 0;
    if (file == juce::File()) { changed = false; comparedFile = file; }
    else if (--untilCompared < 0 && !juce::ModifierKeys::getCurrentModifiers().isAnyMouseButtonDown())
    {
        changed = processor.isKitChanged();
        comparedFile = file;
        untilCompared = 20;
    }

    if (search == nullptr) return;
    if (search->finished.load()) finishSearch();
    else if (strip.message() == 0) search.reset(); // closing its message stops the search
    else if (strip.message() == searchMessage)
        searchMessage = strip.say("Looking for missing files" + dots, "  " + countOf(search->looked.load(), "file") + " so far in " + searchedFolder);
}

//==============================================================================
void KitFiles::showMenu(juce::Component& target)
{
    enum { newKit = 1, openKit, saveKit, saveSamples, locateFiles };
    menuTarget = &target;
    juce::PopupMenu menu;
    menu.setLookAndFeel(&target.getLookAndFeel());
    const auto item = [&menu](int id, const juce::String& text, const juce::String& note = {}, bool enabled = true)
    {
        juce::PopupMenu::Item i(text);
        i.itemID = id;
        i.isEnabled = enabled;
        i.shortcutKeyDescription = note;
        menu.addItem(i);
    };
    item(newKit, "New kit");
    item(openKit, "Open kit" + dots);
    menu.addSeparator();
    item(saveKit, "Save kit" + dots, "refers to the files", sounds.all().any());
    item(saveSamples, "Save kit with samples" + dots, "folder to take along", sounds.all().any());
    menu.addSeparator();
    item(locateFiles, "Locate missing files" + dots, {}, missingCount > 0);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&target), [safe = juce::WeakReference<KitFiles>(this)](int result)
    {
        if (safe == nullptr) return;
        auto& self = *safe;
        if (result == newKit) self.startNew();
        else if (result == openKit)
            self.choose("Open a kit", self.kitFolder(), kitWildcard, juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [&self](const juce::File& f) { self.open(f); });
        else if (result == saveKit)
        {
            const auto now = self.processor.getKitFile();
            self.choose("Save the kit", now != juce::File() ? now : self.kitFolder().getChildFile("My kit.mskit"), kitWildcard,
                        juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                        [&self](const juce::File& f) { self.save(f); });
        }
        else if (result == saveSamples)
            self.choose("Choose where to put the folder with the kit and its samples", self.kitFolder(), {}, juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [&self](const juce::File& f) { self.saveWithSamples(f); });
        else if (result == locateFiles) self.chooseSearchFolder();
    });
}

void KitFiles::choose(const juce::String& title, const juce::File& start, const juce::String& wildcard, int flags, std::function<void(const juce::File&)> then)
{
    chooser = std::make_unique<juce::FileChooser>(title, start, wildcard);
    chooser->launchAsync(flags, [safe = juce::WeakReference<KitFiles>(this), then](const juce::FileChooser& fc)
    {
        if (const auto file = fc.getResult(); safe != nullptr && file != juce::File()) then(file);
    });
}

juce::File KitFiles::kitFolder() const
{
    if (const auto file = processor.getKitFile(); file != juce::File()) return file.getParentDirectory();
    return lastKitFolder.isDirectory() ? lastKitFolder : juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
}

void KitFiles::startNew()
{
    sounds.endDrag();
    processor.startNewKit();
    strip.close();
    if (onNewSounds) onNewSounds();
}

void KitFiles::open(const juce::File& file)
{
    sounds.endDrag();
    juce::MouseCursor::showWaitCursor();
    const int notFound = processor.loadKitFromFile(file, true);
    juce::MouseCursor::hideWaitCursor();
    if (notFound < 0) { strip.say("Nothing was opened. ", file.getFileName() + " is not a MultiSamplomatic kit.", true); return; }
    lastKitFolder = file.getParentDirectory();
    processor.notifyStateChanged();
    if (notFound > 0) strip.say(countOf(notFound, "sound") + (notFound == 1 ? " has no file. " : " have no files. "), "Their settings are kept. Use the red button at the top to locate the files.", true);
    else strip.close();
    if (onNewSounds) onNewSounds();
}

void KitFiles::save(const juce::File& chosen)
{
    const auto file = chosen.hasFileExtension("mskit") ? chosen : chosen.getSiblingFile(chosen.getFileName() + ".mskit");
    // The file window has only asked about the name as it was typed.
    if (file != chosen && file.existsAsFile()) { strip.say("Not saved. ", file.getFileName() + " already exists. To replace it, choose it in the file window.", true); return; }
    if (!processor.saveKitToFile(file)) { strip.say("Not saved. ", file.getFullPathName() + " cannot be written.", true); return; }
    processor.rememberKitFile(file);
    lastKitFolder = file.getParentDirectory();
    untilCompared = 0;
    strip.say("Kit saved. ", "It refers to the samples where they are now: do not move or delete them.");
}

void KitFiles::saveWithSamples(const juce::File& parentFolder)
{
    juce::File saved;
    int notCopied = 0;
    juce::MouseCursor::showWaitCursor();
    const auto result = processor.savePortableKit(parentFolder, saved, notCopied);
    juce::MouseCursor::hideWaitCursor();
    if (result.failed()) { strip.say("Not saved. ", result.getErrorMessage().replaceCharacter('\n', ' '), true); return; }
    const auto folder = saved.getParentDirectory().getFullPathName();
    if (notCopied > 0) strip.say("Kit saved without " + countOf(notCopied, "file") + ". ", "The missing ones could not be copied to " + folder, true);
    else strip.say("Kit and samples saved. ", folder);
}

//==============================================================================
void KitFiles::act(Sounds::FileAction action, int slot)
{
    if (!sounds.exists(slot)) return;
    const auto path = processor.getSamplePath(slot);
    const juce::File file(path);
    if (action == Sounds::FileAction::showPath) strip.say(nameOf(path) + "  ", path);
    else if (action == Sounds::FileAction::openFolder)
    {
        if (file.existsAsFile()) file.revealToUser();
        else strip.say("The file is no longer there. ", path, true);
    }
    else
    {
        const bool missingFile = processor.isSampleMissing(slot);
        const auto sample = std::atomic_load(&processor.getSlot(slot).sample);
        choose((missingFile ? "Locate " : "Replace ") + nameOf(path), file.getParentDirectory().isDirectory() ? file : kitFolder(), processor.audioFileWildcard(),
               juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this, slot, path, missingFile, sample](const juce::File& chosen)
        {
            if (std::atomic_load(&processor.getSlot(slot).sample) != sample) return; // the slot has got another sound meanwhile
            if (missingFile) locate(path, chosen); else replace(slot, chosen);
        });
    }
}

void KitFiles::replace(int slot, const juce::File& file)
{
    sounds.endDrag();
    juce::File unreadable;
    if (processor.addSounds({ { file } }, unreadable, slot).empty()) { strip.say("Nothing was replaced. ", file.getFileName() + " cannot be read as audio.", true); return; }
    strip.say("File replaced. ", "The sound keeps its keys and settings. Start, End and the loop begin anew.");
    if (onNewSounds) onNewSounds();
}

void KitFiles::locate(const juce::String& missingPath, const juce::File& file)
{
    sounds.endDrag();
    int count = 0;
    for (int i = 0; i < Processor::numSlots; ++i) count += processor.isSampleMissing(i) && processor.getSamplePath(i) == missingPath;
    if (!processor.locateMissingSamples(missingPath, file)) { strip.say("Nothing was changed. ", file.getFileName() + " cannot be read as audio.", true); return; }
    const int left = missingPaths().size();
    strip.say("File located" + (count > 1 ? " for " + countOf(count, "sound") : juce::String()) + ". ", left > 0 ? countOf(left, "file") + " still missing." : juce::String("No file is missing any more."));
    if (onNewSounds) onNewSounds();
}

//==============================================================================
void KitFiles::chooseSearchFolder()
{
    choose("Choose a folder to look for the missing files, also in the folders inside it", kitFolder(), {},
           juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this](const juce::File& f) { searchIn(f); });
}

void KitFiles::searchIn(const juce::File& folder)
{
    const auto paths = missingPaths();
    if (paths.isEmpty() || !folder.isDirectory()) return;
    searchedFolder = folder.getFullPathName();
    questions.clear();
    findings.clear();
    search = std::make_unique<Search>(folder, paths);
    searchMessage = strip.say("Looking for missing files" + dots, "  in " + searchedFolder);
}

std::vector<KitFiles::Match> KitFiles::rank(const juce::String& missingPath, const juce::Array<juce::File>& sameName)
{
    const auto wanted = stepsOf(missingPath);
    std::vector<Match> matches;
    for (const auto& file : sameName)
    {
        const auto steps = stepsOf(file.getFullPathName());
        int same = 0;
        while (same < wanted.size() && same < steps.size() && wanted[wanted.size() - 1 - same] == steps[steps.size() - 1 - same]) ++same;
        matches.push_back({ file, same });
    }
    std::stable_sort(matches.begin(), matches.end(), [](const Match& a, const Match& b) { return a.score > b.score; });
    return matches;
}

void KitFiles::finishSearch()
{
    const auto done = std::move(search);
    questions.clear();
    findings.clear();
    std::vector<Question> all;
    for (const auto& path : missingPaths())
        if (const auto it = done->found.find(nameOf(path).toLowerCase()); it != done->found.end() && !it->second.isEmpty()) all.push_back({ path, rank(path, it->second) });

    // Taken without asking only if no other file fits as well, and the file fits no other missing one as well.
    for (const auto& q : all)
    {
        const auto& best = q.matches.front();
        bool sure = q.matches.size() == 1 || q.matches[1].score < best.score;
        for (const auto& other : all)
            if (other.path != q.path)
                for (const auto& match : other.matches) if (match.file == best.file && match.score >= best.score) sure = false;
        if (sure) findings.push_back({ q.path, best.file }); else questions.push_back(q);
    }
    askNext();
}

void KitFiles::askNext()
{
    if (questions.empty() || menuTarget == nullptr) { applyFindings(); return; }
    const auto question = questions.front();
    questions.erase(questions.begin());
    juce::PopupMenu menu;
    menu.setLookAndFeel(&menuTarget->getLookAndFeel());
    menu.addSectionHeader("Which file is " + nameOf(question.path) + "?");
    menu.addSectionHeader("It was " + question.path);
    constexpr int skip = 1, first = 2, most = 30;
    for (int i = 0; i < juce::jmin(most, (int)question.matches.size()); ++i)
    {
        const auto& file = question.matches[(size_t)i].file;
        juce::PopupMenu::Item item(file.getFullPathName());
        item.itemID = first + i;
        item.shortcutKeyDescription = juce::File::descriptionOfSizeInBytes(file.getSize());
        menu.addItem(item);
    }
    menu.addSeparator();
    menu.addItem(skip, "Leave it missing");
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(menuTarget.getComponent()), [safe = juce::WeakReference<KitFiles>(this), question](int result)
    {
        if (safe == nullptr) return;
        if (result >= first) safe->findings.push_back({ question.path, question.matches[(size_t)(result - first)].file });
        if (result == 0) safe->questions.clear(); // no more questions, but what is found is found
        safe->askNext();
    });
}

void KitFiles::applyFindings()
{
    sounds.endDrag();
    juce::MouseCursor::showWaitCursor();
    int located = 0;
    juce::String unreadable;
    for (const auto& [path, file] : findings)
    {
        if (processor.locateMissingSamples(path, file, located == 0)) ++located;
        else unreadable = file.getFileName();
    }
    juce::MouseCursor::hideWaitCursor();
    findings.clear();
    const int left = missingPaths().size();
    const auto rest = (left > 0 ? countOf(left, "file") + " still missing." : juce::String("No file is missing any more."))
                    + (unreadable.isNotEmpty() ? " " + unreadable + " cannot be read as audio." : juce::String());
    if (located == 0) strip.say("Nothing found in " + searchedFolder + ". ", rest, true);
    else strip.say(countOf(located, "file") + " located. ", rest, left > 0);
    if (located > 0 && onNewSounds) onNewSounds();
}
}
