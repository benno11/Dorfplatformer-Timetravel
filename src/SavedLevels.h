#pragma once
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

namespace SavedLevels {
namespace fs=std::filesystem;
struct Entry {
    fs::path path;
    std::string name, owner;
    int difficulty=0;
};
inline fs::path directory(const std::string& root) { return fs::path(root)/"user_levels"; }
inline bool regular(const fs::path& path) {
    std::error_code ec;
    return fs::is_regular_file(fs::symlink_status(path,ec)) && !ec;
}
inline bool validFile(const fs::path& path) {
    std::error_code ec;
    return path.extension()==".bin" && regular(path) && fs::file_size(path,ec)>0 && !ec;
}
inline fs::path metadata(const fs::path& path) { auto p=path; p+=".json"; return p; }
// POSIX rename replaces atomically; on a platform that rejects replacement,
// retain the previous copy under a temporary backup until the new one commits.
inline bool replaceFile(const fs::path& temporary,const fs::path& destination) {
    std::error_code ec;
    fs::rename(temporary,destination,ec);
    if(!ec)return true;
    if(!regular(temporary)||!regular(destination))return false;
    auto backup=destination;backup+=".previous";
    ec.clear();
    if(fs::exists(fs::symlink_status(backup,ec)))return false;
    ec.clear();fs::rename(destination,backup,ec);
    if(ec)return false;
    fs::rename(temporary,destination,ec);
    if(ec) {
        std::error_code restore;fs::rename(backup,destination,restore);
        return false;
    }
    fs::remove(backup,ec);
    return true;
}
inline bool writeMetadata(const fs::path& path,const std::string& name,const std::string& owner,int difficulty) {
    if(!validFile(path))return false;
    auto destination=metadata(path), temporary=destination; temporary+=".tmp";
    std::error_code ec;
    if(fs::is_symlink(fs::symlink_status(temporary,ec)))return false;
    {
        std::ofstream out(temporary,std::ios::binary|std::ios::trunc);
        if(!out)return false;
        out<<nlohmann::json{{"name",name},{"owner",owner},{"difficulty",std::clamp(difficulty,0,9)}}.dump();
        if(!out)return false;
    }
    return replaceFile(temporary,destination);
}
inline std::string legacyName(const fs::path& path) {
    auto name=path.stem().string();
    auto split=name.rfind('_');
    if(split!=std::string::npos && split+1<name.size() &&
        std::all_of(name.begin()+split+1,name.end(),[](char c){return c>='0'&&c<='9';}))
        name.resize(split);
    std::replace(name.begin(),name.end(),'_',' ');
    return name;
}
inline std::vector<Entry> list(const fs::path& dir) {
    std::vector<Entry> out;
    std::error_code ec;
    if(!fs::is_directory(fs::symlink_status(dir,ec)) || ec)return out;
    for(fs::directory_iterator it(dir,fs::directory_options::skip_permission_denied,ec),end;!ec&&it!=end;it.increment(ec)) {
        const auto path=it->path();
        if(!validFile(path))continue;
        Entry entry{path,legacyName(path),{},0};
        const auto info=metadata(path);
        std::error_code sizeError;
        if(regular(info) && fs::file_size(info,sizeError)<=65536 && !sizeError) {
            try {
                std::ifstream input(info);
                const auto data=nlohmann::json::parse(input);
                const auto name=data.value("name",entry.name);
                if(!name.empty())entry.name=name;
                entry.owner=data.value("owner",std::string{});
                entry.difficulty=std::clamp(data.value("difficulty",0),0,9);
            } catch(...) {}
        }
        out.push_back(std::move(entry));
    }
    std::sort(out.begin(),out.end(),[](const Entry& a,const Entry& b){
        return a.name==b.name?a.path<b.path:a.name<b.name;
    });
    return out;
}
inline bool remove(const fs::path& dir,const fs::path& path) {
    std::error_code ec;
    if(!fs::is_directory(fs::symlink_status(dir,ec)) || ec ||
        path.parent_path().lexically_normal()!=dir.lexically_normal() || !validFile(path))return false;
    if(!fs::remove(path,ec)||ec)return false;
    fs::remove(metadata(path),ec);
    return true;
}
}
