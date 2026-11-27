/*  ML Model Cache
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Manage the on-disk cache of compiled ML models on macOS.
 *
 */

#ifndef PokemonAutomation_ML_ModelCache_H
#define PokemonAutomation_ML_ModelCache_H

#include <cstdint>
#include <memory>
#include <string>

class QLockFile;

namespace PokemonAutomation{

class Logger;
class UnitTestDatabase;

namespace ML{


//  Specified Limits on the model cache to keep it from growing forever.
struct ModelCachePruneLimits{
    //  When the whole cache is larger than this, delete the least recently used
    //  folders until it fits or all folders are within
    //  `min_unused_seconds_for_size_pruning`.
    uint64_t max_total_bytes = (uint64_t)1 << 30;       //  1 GiB
    //  Never delete a folder used within this time.
    int64_t min_unused_seconds_for_size_pruning = 30 * 24 * 60 * 60;   //  30 days
};


//  Generate a model cache folder name for a given ML model's path.
//  It is the model's filename followed by a hash of its absolute path, so it is
//  readable when browsing the cache and won't collide with another model of the
//  same name.
//  e.g. ".../DownloadedResources/PokemonSV/AreaZero/A0-station-1.onnx"
//    -> "A0-station-1-3f9c0a7d12e45b68"
std::string model_cache_folder_name(const std::string& model_path);


// Create the path to the model cache folder.
//
// It also uses a lock file to lock the cache folder path so other processes
// cannot race on the same model cache. The lock file will be released when
// this `ModelCacheFolder` is destroyed.
//
// After it creates the model cache folder, it will also prune other old
// cache folders in the cache root to control total cache size.
// While checking tag files and pruning, it also uses another lock file
// to briefly lock the entire cache root folder.
//
// Cache root folder structre:
// ModelCache/
// ├── cache_root.lock   <- locked while 
// ├── A0-station-1-3f9c0a7d12e45b68/
// │   ├── HASH.txt
// │   ├── LAST_USED.txt
// │   └── <CoreML files>
// └── A0-station-1-3f9c0a7d12e45b68.lock
class ModelCacheFolder{
public:
    // - model_path: this is the path to the ML model. Must be a path
    //   that can lead to the actual ML model file to read its data.
    ModelCacheFolder(
        const std::string& cache_root,
        const std::string& model_path,
        const ModelCachePruneLimits& limits = ModelCachePruneLimits()
    );
    // Release the lock file.
    ~ModelCacheFolder();
    ModelCacheFolder(const ModelCacheFolder&) = delete;
    void operator=(const ModelCacheFolder&) = delete;

    //  Folder path to give CoreML as "ModelCacheDirectory". Does not end with "/".
    //  Empty if sth wrong when creating the model cache folder (e.g. the cache
    //  folder could not be locked).
    const std::string& path() const{ return m_path; }

    //  Record that the folder now holds a cache built from the model file, by
    //  writing the model's hash into HASH.txt.
    //  Does nothing if `path()` is empty.
    void mark_complete() const;

    //  Delete the cache folder. This can happen if there is sth wrong in the
    //  middle of building the cache folder.
    //  Does nothing if `path()` is empty.
    void discard() const;

private:
    std::string m_folder_name;
    std::string m_path;
    std::string m_model_hash;
    bool m_hash_matched = false;
    std::unique_ptr<QLockFile> m_folder_lock;
};


void add_tests_ModelCache(UnitTestDatabase& database);


}
}
#endif
