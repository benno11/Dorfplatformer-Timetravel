#include "SavedLevels.h"
#include <chrono>
#include <stdexcept>
#include <iostream>
static void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
int main(){
    namespace fs=std::filesystem;
    const auto root=fs::temp_directory_path()/("df-saved-test-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const auto dir=SavedLevels::directory(root.string());
    fs::create_directories(dir);
    try {
        auto a=dir/"old_level_123.bin",b=dir/"new_456.bin",outside=root/"local.bin";
        std::ofstream(a)<<"old";
        std::ofstream(b)<<"new";
        std::ofstream(outside)<<"local";
        std::ofstream(dir/"empty.bin");
        std::ofstream(dir/"partial.bin.tmp")<<"partial";
        auto temp=b;temp+=".tmp";
        std::ofstream(temp)<<"updated";
        require(SavedLevels::replaceFile(temp,b)&&!fs::exists(temp),"Update did not replace downloaded copy");
        require(!SavedLevels::replaceFile(temp,b)&&fs::exists(b),"Failed update deleted the previous copy");
        require(SavedLevels::writeMetadata(b,"New level","Creator",7),"Metadata not persisted");
        auto levels=SavedLevels::list(dir);
        require(levels.size()==2,"Legacy and new downloads not detected exclusively");
        require(levels[0].name=="New level"&&levels[0].owner=="Creator"&&levels[0].difficulty==7,"Metadata lost");
        require(levels[1].name=="old level","Legacy name not recovered");
        require(!SavedLevels::remove(dir,outside)&&fs::exists(outside),"Removal escaped saved folder");
        require(SavedLevels::remove(dir,b)&&!fs::exists(SavedLevels::metadata(b)),"Removal failed");
        require(SavedLevels::list(dir).size()==1&&fs::exists(a),"Other saved level removed");
        std::ofstream(SavedLevels::metadata(a))<<"bad json";
        require(SavedLevels::list(dir).size()==1,"Broken metadata hides download");
    }catch(...){fs::remove_all(root);throw;}
    fs::remove_all(root);
    std::cout<<"Saved level persistence and removal passed\n";
}
