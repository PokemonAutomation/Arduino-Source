/*  ML Model Cache
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <exception>
#include <fstream>
#include <locale>
#include <stdexcept>
#include <vector>
#include <QLockFile>
#include <QString>
#include "Common/Cpp/Filesystem/Filesystem.h"
#include "Common/Cpp/Logging/AbstractLogger.h"
#include "Common/Cpp/TestRunners/UnitTest.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/Logging/Logger.h"
#include "CommonFramework/Tools/FileHash.h"
#include "ML_ModelCache.h"

namespace PokemonAutomation{
namespace ML{


namespace{

//  File inside each model cache folder holding the SHA-256 hash of the model file
//  that the cache was built from.
const char HASH_FILE_NAME[] = "HASH.txt";
//  File inside each model cache folder holding the last time (seconds since the
//  Unix epoch) a session was created from the folder.
const char LAST_USED_FILE_NAME[] = "LAST_USED.txt";


//  File in the cache root, locked while preparing a model folder or pruning.
const char ROOT_LOCK_FILE_NAME[] = "cache_root.lock";

//  How long to wait for another loader of the same model to finish compiling it.
//  CoreML compiles even large models (e.g. SAM) well within this.
constexpr int FOLDER_LOCK_TIMEOUT_MS = 5 * 60 * 1000;   //  5 min
//  How long to wait for the cache-wide lock. The lock is only held for file checks
//  and pruning, so it should be relatively quick.
constexpr int ROOT_LOCK_TIMEOUT_MS = 60 * 1000; //  1 min


//  QLockFile works both as a short-term sync (e.g. check a config file) and as a long-term
//  critical section guard (e.g. claim a file is being edited).
//
//  Short-term protection:
//  Call `lock()` to wait until the resource is available.
//  Long-term protection:
//  Call `setStaleLockTime(0ms)` and then `tryLock()` with a short timeout. When timeout, can
//  warn user the resource is unavailable.
//
//  If the process holding the lock crashes, the lock file stays on disk and can prevent any
//  other process from accessing it. So, QLockFile tries to detect such a "stale" lock file
//  based on the processID written into the file. To cover the situation that processID got
//  reused meanwhile, compare the process names. If the names differ, the lock file is
//  considered stale. Additionally, the last modification time of the lock file is taken into
//  account. If the lock file is found to be stale, it will be deleted.


//  Make a lock file that works across threads and app instances.
std::unique_ptr<QLockFile> make_lock_file(const std::string& lock_path){
    auto lock = std::make_unique<QLockFile>(QString::fromStdString(lock_path));
    //  stale lock time 0 means QLockFile will never treat a lock file as stale based
    //  on time.
    lock->setStaleLockTime(0);
    return lock;
}

//  Lock "cache_root.lock" in `cache_root` (which ends with "/"), waiting up to
//  ROOT_LOCK_TIMEOUT_MS. Return nullptr and log if the lock cannot be taken.
//  The lock is released when the returned object is destroyed.
std::unique_ptr<QLockFile> lock_cache_root(Logger& logger, const std::string& cache_root){
    Filesystem::create_directories(cache_root);
    std::unique_ptr<QLockFile> lock = make_lock_file(cache_root + ROOT_LOCK_FILE_NAME);
    if (!lock->tryLock(ROOT_LOCK_TIMEOUT_MS)){
        logger.log(
            "Could not lock the ML model cache " + cache_root + ROOT_LOCK_FILE_NAME +
            " (error " + std::to_string((int)lock->error()) + ")."
        );
        return nullptr;
    }
    return lock;
}

//  Return `path` ending with "/".
std::string with_trailing_slash(std::string path){
    if (!path.empty() && path.back() != '/'){
        path += '/';
    }
    return path;
}


int64_t current_unix_seconds(){
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()
    ).count();
}

//  Read the first whitespace-separated word of a small text file.
//  Return an empty string if the file does not exist or cannot be read.
std::string read_first_word(const std::string& file_path){
    std::ifstream fin(Filesystem::Path(file_path).stdpath());
    std::string word;
    if (fin){
        fin >> word;
    }
    return word;
}

//  The reason the last file step failed, from `errno`.
//
//  We need this helper function instead of calling `std::strerror(errno)` directly because:
//    - `std::ofstream` is not required to set `errno` when it fails, so we need to handle
//      `errno == 0`.
//    - A subsequent file function can overwrite the buffer storing `strerror()`, so we need
//      to save the error message as std::string first.
std::string errno_message(){
    return errno == 0 ? std::string("unknown error") : std::string(std::strerror(errno));
}

//  Write a small text file atomically: write a temporary file next to it, then
//  rename it into place. Another instance reading the file at the same moment sees
//  either the old or the new contents, never an empty or half-written file.
//  Throws std::runtime_error if the temporary file cannot be opened or written, or
//  if the rename fails. The temporary file is deleted in each case.
void write_text_file(const std::string& file_path, const std::string& text){
    const Filesystem::Path path(file_path);
    const Filesystem::Path temp_path = Filesystem::unique_temp_path(path);
    {
        errno = 0;
        std::ofstream fout(temp_path.stdpath());
        if (!fout){
            const std::string reason = errno_message();
            Filesystem::remove_no_throw(temp_path);
            throw std::runtime_error("Failed to open tmp file " + temp_path.string() + ": " + reason);
        }
        errno = 0;
        fout << text;
        fout.flush();
        if (!fout){
            const std::string reason = errno_message();
            Filesystem::remove_no_throw(temp_path);
            throw std::runtime_error("Failed to write to tmp file " + temp_path.string() + ": " + reason);
        }
    }
    std::error_code ec;
    Filesystem::rename(temp_path, path, ec);
    if (ec){
        Filesystem::remove_no_throw(temp_path);
        throw std::runtime_error("Failed to write " + file_path + ": " + ec.message());
    }
}

//  Read when a cache folder was last used. Return 0 (i.e. the oldest possible
//  time) if LAST_USED.txt is missing or does not hold a number.
//  A missing LAST_USED.txt is a normal case (e.g. a folder made by an older version
//  of this program), so parse with `std::from_chars()`, which reports a bad number
//  through its return value, instead of `std::stoll()`, which throws.
int64_t read_last_used(const std::string& folder_path){
    const std::string word = read_first_word(folder_path + "/" + LAST_USED_FILE_NAME);
    const char* end = word.data() + word.size();
    int64_t seconds = 0;
    const std::from_chars_result result = std::from_chars(word.data(), end, seconds);
    return result.ec == std::errc() && result.ptr == end ? seconds : 0;
}
//  Throws std::runtime_error if the write fails.
void write_last_used(const std::string& folder_path, int64_t now_seconds){
    write_text_file(folder_path + "/" + LAST_USED_FILE_NAME, std::to_string(now_seconds));
}


//  Given a file path, return the path of a file next to it named
//  <stem><name_suffix><extension>,
//  e.g. "Models/rec.onnx" with suffix "_width480" -> "Models/rec_width480.onnx".
//  Return `file_path` unchanged if `name_suffix` is empty.
Filesystem::Path add_file_name_suffix(
    const Filesystem::Path& file_path,
    const std::string& name_suffix
){
    if (name_suffix.empty()){
        return file_path;
    }
    return file_path.parent_path() / Filesystem::Path(
        file_path.stem().string() + name_suffix + file_path.extension().string()
    );
}


//  Delete some model cache folders inside `cache_root` to control total cache size.
//  This function must be called inside the cache root lock.
void prune_model_cache_locked(
    Logger& logger,
    const std::string& cache_root,
    const std::string& keep_folder_name,
    int64_t now_seconds,
    const ModelCachePruneLimits& limits
){
    struct Folder{
        Filesystem::Path path;
        int64_t last_used;
        std::uintmax_t bytes;
    };

    auto delete_folder = [&](const Folder& folder, const std::string& reason){
        try{
            Filesystem::remove_all(folder.path);
            logger.log(
                "Pruned ML model cache " + folder.path.string() + " (" +
                std::to_string(folder.bytes) + " bytes): " + reason
            );
            return true;
        }catch (const std::exception& e){
            logger.log("Failed to prune ML model cache " + folder.path.string() + ": " + e.what(), LogLevel::Error);
            return false;
        }
    };

    //  Folders that may be deleted, and the total size of the whole cache.
    std::vector<Folder> candidates;
    std::uintmax_t total_bytes = 0;
    for (const Filesystem::Path& entry : Filesystem::list_directory(cache_root)){
        if (!Filesystem::is_directory(entry)){
            continue;
        }
        const std::string path_str = entry.string();
        Folder folder{entry, read_last_used(path_str), Filesystem::folder_size(entry)};
        total_bytes += folder.bytes;
        if (entry.filename().string() == keep_folder_name){
            continue;
        }
        candidates.emplace_back(std::move(folder));
    }

    //   1. Delete every folder without a readable LAST_USED.txt, e.g. one made by an
    //      older version of this program, or one broken by a crash.
    std::vector<Folder> remaining;
    for (Folder& folder : candidates){
        if (folder.last_used == 0 &&
            delete_folder(folder, "legacy or broken cache folder, no last used flag file")
        ){
            total_bytes -= folder.bytes;
        }else{
            remaining.emplace_back(std::move(folder));
        }
    }

    //   2. Delete the least recently used folders while the cache is too large,
    //      but stop at folders that were used recently.
    std::sort(
        remaining.begin(), remaining.end(),
        [](const Folder& x, const Folder& y){ return x.last_used < y.last_used; }
    );
    for (const Folder& folder : remaining){
        if (total_bytes <= (std::uintmax_t)limits.max_total_bytes){
            break;
        }
        if (now_seconds - folder.last_used <= limits.min_unused_seconds_for_size_pruning){
            break;
        }
        if (delete_folder(folder, "cache is over " + std::to_string(limits.max_total_bytes) + " bytes")){
            total_bytes -= folder.bytes;
        }
    }
}


}   //  anonymous namespace


std::string model_cache_folder_name(
    const std::string& model_path,
    const std::string& model_name_suffix = ""
){
    //  A variant of the model is named as if its file had the suffix, so both the
    //  readable stem and the path hash below differ between variants.
    const Filesystem::Path absolute_path = add_file_name_suffix(
        Filesystem::absolute(model_path).lexically_normal(), model_name_suffix
    );

    //  Keep only characters that are safe in a folder name on every platform:
    //  ASCII letters and digits, '-', '_' and '.'.
    //
    //  `std::locale::classic()` keeps `std::isalnum()` to ASCII, so any non-ASCII
    //  bytes return false.
    //  Otherwise, `isalnum(c)` follows the C locale, which can be set to the OS locale
    //  when Qt is initialized. Under a UTF-8 locale, `isalnum(c)` may accept only one
    //  byte from a multi-byte character, creating a weird folder name.
    const std::locale& ascii = std::locale::classic();
    const std::string stem = absolute_path.stem().string();
    std::string sanitized_stem;
    for (char c : stem){
        const bool safe = std::isalnum(c, ascii) || c == '-' || c == '_' || c == '.';
        if (!safe){
            if (sanitized_stem.size() > 0 && sanitized_stem.back() != '_'){
                sanitized_stem.push_back('_');
            }
        }else{
            sanitized_stem.push_back(c);
        }
    }
    if (sanitized_stem.size() > 64){
        sanitized_stem.resize(64);
    }

    const size_t path_hash = std::hash<std::string>()(absolute_path.string_slash_normalized());
    char hex[17];
    snprintf(hex, sizeof(hex), "%016llx", (unsigned long long)path_hash);
    return sanitized_stem + "-" + hex;
}


void prune_model_cache(
    Logger& logger,
    const std::string& cache_root,
    const std::string& keep_folder_name,
    int64_t now_seconds,
    const ModelCachePruneLimits& limits
){
    const std::string root = with_trailing_slash(cache_root);
    std::unique_ptr<QLockFile> root_lock = lock_cache_root(logger, root);
    if (!root_lock){
        return;
    }
    prune_model_cache_locked(logger, root, keep_folder_name, now_seconds, limits);
}



ModelCacheFolder::ModelCacheFolder(
    const std::string& cache_root,
    const std::string& model_path,
    const std::string& model_name_suffix,
    const ModelCachePruneLimits& limits
)
    : m_folder_name(model_cache_folder_name(model_path, model_name_suffix))
    , m_model_hash(hash_file(model_path))
{
    Logger& logger = global_logger_tagged();
    const std::string root = with_trailing_slash(cache_root);
    const std::string cache_path = root + m_folder_name;

    try{
        Filesystem::create_directories(root);

        //   1. Lock this model's folder until this object is destroyed. If another
        //      thread or instance is creating a session from it, wait for it to finish.
        m_folder_lock = make_lock_file(cache_path + ".lock");
        if (!m_folder_lock->tryLock(FOLDER_LOCK_TIMEOUT_MS)){
            logger.log(
                "Could not lock the ML model cache " + cache_path + " (error " +
                std::to_string((int)m_folder_lock->error()) + "). Loading the model without a cache."
            );
            m_folder_lock.reset();
            return; //  return without assigning `m_path`.
        }

        //   2. Lock the whole cache while checking the folder and pruning.
        std::unique_ptr<QLockFile> root_lock = lock_cache_root(logger, root);
        if (!root_lock){
            logger.log("Loading the ML model without a cache.");
            return; //  return without assigning `m_path`.
        }

        //  Check if the model file hash matches the stored hash.
        const std::string stored_hash = read_first_word(cache_path + "/" + HASH_FILE_NAME);
        m_hash_matched = !m_model_hash.empty() && stored_hash == m_model_hash;
        if (!m_hash_matched && !m_model_hash.empty() && Filesystem::exists(cache_path)){
            logger.log("ML model file changed, deleting its old model cache: " + cache_path);
            Filesystem::remove_all(cache_path);
        }

        Filesystem::create_directories(cache_path);
        write_last_used(cache_path, current_unix_seconds());
        m_path = cache_path;

        //  Clean up old model cache folders
        try{
            prune_model_cache_locked(logger, root, m_folder_name, current_unix_seconds(), limits);
        }catch (const std::exception& e){
            logger.log("Failed to prune ML model cache in " + root + ": " + e.what(), LogLevel::Error);
        }
    }catch (const std::exception& e){
        logger.log("Failed to prepare ML model cache " + cache_path + ": " + e.what(), LogLevel::Error);
        m_path.clear();
    }
}

ModelCacheFolder::~ModelCacheFolder() = default;

void ModelCacheFolder::mark_complete() const{
    if (m_path.empty() || m_hash_matched || m_model_hash.empty()){
        return;
    }
    try{
        write_text_file(m_path + "/" + HASH_FILE_NAME, m_model_hash);
    }catch (const std::exception& e){
        global_logger_tagged().log("Failed to write ML model cache hash " + m_path + ": " + e.what(), LogLevel::Error);
    }
}

void ModelCacheFolder::discard() const{
    if (m_path.empty()){
        return;
    }
    Logger& logger = global_logger_tagged();
    try{
        //  We are still holding the folder lock, so no other loader is using this folder.
        Filesystem::remove_all(m_path);
        //  The cache folder lock file is outside the folder, next to the folder, so
        //  the lock file won't be deleted here.
        logger.log("Deleted ML model cache that failed to load: " + m_path);
    }catch (const std::exception& e){
        logger.log("Failed to delete ML model cache " + m_path + ": " + e.what(), LogLevel::Error);
    }
}




//
//  Unit Tests
//

namespace{

constexpr int64_t DAY = 24 * 60 * 60;

//  An empty folder for one test inside the unit test debug folder.
std::string make_test_root(const std::string& test_name){
    const std::string root = UNIT_TEST_DEBUG_PATH() + "ModelCache/" + test_name;
    Filesystem::remove_all(root);
    Filesystem::create_directories(root);
    return root;
}

//  Make a fake model cache folder holding `payload_bytes` bytes of data.
//  `last_used` < 0 means the folder has no LAST_USED.txt.
void make_test_folder(const std::string& root, const std::string& name, int64_t last_used, size_t payload_bytes){
    const std::string folder = root + "/" + name;
    Filesystem::create_directories(folder);
    write_text_file(folder + "/payload.bin", std::string(payload_bytes, 'x'));
    if (last_used >= 0){
        write_last_used(folder, last_used);
    }
}

//  Return an error message naming every folder in `expected_present` that is gone
//  and every folder in `expected_gone` that is still there. Empty if all match.
std::string check_folders(
    const std::string& root,
    const std::vector<std::string>& expected_present,
    const std::vector<std::string>& expected_gone
){
    std::string errors;
    for (const std::string& name : expected_present){
        if (!Filesystem::exists(root + "/" + name)){
            errors += "Folder " + name + " was pruned but should be kept. ";
        }
    }
    for (const std::string& name : expected_gone){
        if (Filesystem::exists(root + "/" + name)){
            errors += "Folder " + name + " was kept but should be pruned. ";
        }
    }
    return errors;
}


//  Prune folders without LAST_USED.txt, then the least recently used folders until
//  the cache fits.
class Test_ModelCache_PruneLegacyThenSize : public UnitTest{
public:
    Test_ModelCache_PruneLegacyThenSize()
        : UnitTest("ML::ModelCache::PruneLegacyThenSize")
    {}
    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        const std::string root = make_test_root("PruneLegacyThenSize");
        const int64_t now = 1000 * DAY;
        make_test_folder(root, "unused70", now - 70 * DAY, 1000);
        make_test_folder(root, "no_last_used", -1, 1000);
        make_test_folder(root, "unused40", now - 40 * DAY, 1000);
        make_test_folder(root, "unused35", now - 35 * DAY, 1000);
        make_test_folder(root, "unused10", now - 10 * DAY, 1000);
        make_test_folder(root, "keep", now - 90 * DAY, 1000);

        //  The limits are set here, so changing the defaults does not change what
        //  this test checks.
        //  The first pass removes only "no_last_used", the folder without
        //  LAST_USED.txt. That leaves 5 folders of ~1000 bytes (~5000 bytes), "keep"
        //  included, since it counts toward the total. The size pass then removes
        //  the least recently used folders: "unused70" leaves ~4000, "unused40"
        //  ~3000 and "unused35" ~2000, which fits. "keep" stays even though it is
        //  the oldest.
        ModelCachePruneLimits limits;
        limits.max_total_bytes = 2500;
        limits.min_unused_seconds_for_size_pruning = 30 * DAY;
        prune_model_cache(logger, root, "keep", now, limits);

        const std::string errors = check_folders(
            root,
            {"unused10", "keep"},
            {"unused70", "no_last_used", "unused40", "unused35"}
        );
        return errors.empty() ? UnitTestResult(true) : UnitTestResult(errors);
    }
};

//  Recently used folders are kept even when the cache is over the size limit.
class Test_ModelCache_KeepRecentOverSize : public UnitTest{
public:
    Test_ModelCache_KeepRecentOverSize()
        : UnitTest("ML::ModelCache::KeepRecentOverSize")
    {}
    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        const std::string root = make_test_root("KeepRecentOverSize");
        const int64_t now = 1000 * DAY;
        make_test_folder(root, "unused45", now - 45 * DAY, 1000);
        make_test_folder(root, "unused20", now - 20 * DAY, 1000);
        make_test_folder(root, "unused5", now - 5 * DAY, 1000);

        //  Only "unused45" is older than 30 days, so only it is pruned, and the
        //  cache stays over the 500-byte limit.
        ModelCachePruneLimits limits;
        limits.max_total_bytes = 500;
        limits.min_unused_seconds_for_size_pruning = 30 * DAY;
        prune_model_cache(logger, root, "", now, limits);

        const std::string errors = check_folders(root, {"unused20", "unused5"}, {"unused45"});
        return errors.empty() ? UnitTestResult(true) : UnitTestResult(errors);
    }
};

//  Folder names are stable per path and differ between models with the same file name.
class Test_ModelCache_FolderName : public UnitTest{
public:
    Test_ModelCache_FolderName()
        : UnitTest("ML::ModelCache::FolderName")
    {}
    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        const std::string a = model_cache_folder_name("Models/GameA/detector.onnx");
        const std::string a_again = model_cache_folder_name("Models/GameA/../GameA/detector.onnx");
        const std::string b = model_cache_folder_name("Models/GameB/detector.onnx");
        const std::string odd = model_cache_folder_name("Models/my model (v2).onnx");
        //  "café.onnx": the two UTF-8 bytes of "é" (C3 A9) become one '_', whatever
        //  the app's locale is.
        const std::string accented = model_cache_folder_name("Models/caf\xC3\xA9.onnx");
        const std::string a_width480 =
            model_cache_folder_name("Models/GameA/detector.onnx", "_width480");
        const std::string a_width480_file =
            model_cache_folder_name("Models/GameA/detector_width480.onnx");
        if (a != a_again){
            return "Same model path gave different folder names: " + a + " vs " + a_again;
        }
        if (a == b){
            return "Different model paths gave the same folder name: " + a;
        }
        if (!a.starts_with("detector-")){
            return "Folder name does not start with the model name: " + a;
        }
        if (!odd.starts_with("my_model_v2_-")){
            return "Unsafe characters were not replaced: " + odd;
        }
        if (!accented.starts_with("caf_-")){
            return "Non-ASCII characters were not replaced: " + accented;
        }
        if (a_width480 != a_width480_file){
            return "A model name suffix did not name the folder as if the model file "
                "had the suffix: " + a_width480 + " vs " + a_width480_file;
        }
        if (!a_width480.starts_with("detector_width480-")){
            return "Folder name does not start with the model name and suffix: " +
                a_width480;
        }
        return true;
    }
};

//  A changed model file deletes only its own cache; an unchanged one keeps it.
class Test_ModelCache_ModelUpdate : public UnitTest{
public:
    Test_ModelCache_ModelUpdate()
        : UnitTest("ML::ModelCache::ModelUpdate")
    {}
    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        const std::string root = make_test_root("ModelUpdate");
        const std::string cache_root = root + "/Cache";
        const std::string model_a = root + "/model_a.onnx";
        const std::string model_b = root + "/model_b.onnx";
        write_text_file(model_a, "weights a v1");
        write_text_file(model_b, "weights b v1");

        //  Build a "cache" for each model.
        std::string folder_a, folder_b;
        {
            ModelCacheFolder cache_a(cache_root, model_a);
            ModelCacheFolder cache_b(cache_root, model_b);
            folder_a = cache_a.path();
            folder_b = cache_b.path();
            write_text_file(folder_a + "/compiled", "a");
            write_text_file(folder_b + "/compiled", "b");
            cache_a.mark_complete();
            cache_b.mark_complete();
        }

        //  Loading both again keeps both caches.
        {
            ModelCacheFolder cache_a(cache_root, model_a);
            ModelCacheFolder cache_b(cache_root, model_b);
        }
        if (!Filesystem::exists(folder_a + "/compiled") || !Filesystem::exists(folder_b + "/compiled")){
            return "Loading unchanged models deleted their caches.";
        }

        //  New weights for model A delete only model A's cache.
        write_text_file(model_a, "weights a v2");
        {
            ModelCacheFolder cache_a(cache_root, model_a);
        }
        if (Filesystem::exists(folder_a + "/compiled")){
            return "Model A changed but its old cache was kept.";
        }
        if (!Filesystem::exists(folder_b + "/compiled")){
            return "Model A changed and model B's cache was deleted.";
        }

        //  The atomic writes of HASH.txt and LAST_USED.txt leave no temporary files.
        for (const Filesystem::Path& entry : Filesystem::list_directory(root, true)){
            if (entry.filename().string().find(".tmp-") != std::string::npos){
                return "Temporary file left behind: " + entry.string();
            }
        }
        return true;
    }
};

//  `discard()` deletes the folder, and the next load starts with an empty folder.
class Test_ModelCache_Discard : public UnitTest{
public:
    Test_ModelCache_Discard()
        : UnitTest("ML::ModelCache::Discard")
    {}
    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        const std::string root = make_test_root("Discard");
        const std::string cache_root = root + "/Cache";
        const std::string model = root + "/model.onnx";
        write_text_file(model, "weights");

        std::string folder;
        {
            ModelCacheFolder cache(cache_root, model);
            folder = cache.path();
            write_text_file(folder + "/compiled", "broken");
            cache.mark_complete();
        }
        {
            ModelCacheFolder cache(cache_root, model);
            if (!Filesystem::exists(folder + "/compiled")){
                return "The cache was deleted before discard() was called.";
            }
            cache.discard();
            if (Filesystem::exists(folder)){
                return "discard() did not delete the folder.";
            }
        }
        {
            ModelCacheFolder cache(cache_root, model);
            if (Filesystem::exists(folder + "/compiled") || Filesystem::exists(folder + "/" + HASH_FILE_NAME)){
                return "The folder still has old contents after discard().";
            }
        }
        return true;
    }
};

//  Variants of one model, named by different suffixes, have independent cache
//  folders: both can be locked at the same time, and `discard()` of one keeps the
//  other's cache.
class Test_ModelCache_ModelNameSuffix : public UnitTest{
public:
    Test_ModelCache_ModelNameSuffix()
        : UnitTest("ML::ModelCache::ModelNameSuffix")
    {}
    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        const std::string root = make_test_root("ModelNameSuffix");
        const std::string cache_root = root + "/Cache";
        const std::string model = root + "/model.onnx";
        write_text_file(model, "weights");

        //  Check the names first: with the same name, the second `ModelCacheFolder`
        //  below would wait minutes for the first one's lock.
        if (model_cache_folder_name(model, "_width320") ==
            model_cache_folder_name(model, "_width480")
        ){
            return "Two variants got the same cache folder name.";
        }
        ModelCacheFolder cache_320(cache_root, model, "_width320");
        ModelCacheFolder cache_480(cache_root, model, "_width480");
        if (cache_320.path().empty() || cache_480.path().empty()){
            return "Could not lock the cache folders of two variants at the same time.";
        }
        write_text_file(cache_320.path() + "/compiled", "320");
        write_text_file(cache_480.path() + "/compiled", "480");
        cache_480.discard();
        if (Filesystem::exists(cache_480.path())){
            return "discard() did not delete the variant's cache folder.";
        }
        if (!Filesystem::exists(cache_320.path() + "/compiled")){
            return "discard() of one variant deleted another variant's cache.";
        }
        return true;
    }
};

//  A live `ModelCacheFolder` holds its folder's lock file, so another instance cannot
//  take it, and destroying it releases the lock.
class Test_ModelCache_FolderLock : public UnitTest{
public:
    Test_ModelCache_FolderLock()
        : UnitTest("ML::ModelCache::FolderLock")
    {}
    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        const std::string root = make_test_root("FolderLock");
        const std::string cache_root = root + "/Cache";
        const std::string model = root + "/model.onnx";
        write_text_file(model, "weights");

        std::string lock_path;
        {
            ModelCacheFolder cache(cache_root, model);
            if (cache.path().empty()){
                return "Could not lock a fresh cache folder.";
            }
            lock_path = cache.path() + ".lock";
            std::unique_ptr<QLockFile> other = make_lock_file(lock_path);
            if (other->tryLock(0)){
                return "Took the folder lock while a ModelCacheFolder held it.";
            }
        }
        std::unique_ptr<QLockFile> other = make_lock_file(lock_path);
        if (!other->tryLock(0)){
            return "The folder lock was not released when the ModelCacheFolder was destroyed.";
        }
        return true;
    }
};

}   //  anonymous namespace


void add_tests_ModelCache(UnitTestDatabase& database){
    database.add<Test_ModelCache_PruneLegacyThenSize>();
    database.add<Test_ModelCache_KeepRecentOverSize>();
    database.add<Test_ModelCache_FolderName>();
    database.add<Test_ModelCache_ModelUpdate>();
    database.add<Test_ModelCache_Discard>();
    database.add<Test_ModelCache_FolderLock>();
    database.add<Test_ModelCache_ModelNameSuffix>();
}



}
}
