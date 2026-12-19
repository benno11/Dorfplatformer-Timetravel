#include "IntegratedLevelServer.h"
#include "LocalServerSettings.h"
#include <nlohmann/json.hpp>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <thread>
#include <string>
using namespace IntegratedLevelServer;
using Json=nlohmann::json;
int main(int argc,char** argv) {
    namespace fs=std::filesystem;
    const auto dir=fs::temp_directory_path()/("dorf-integrated-test-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    std::string id;
    const auto payload=Json({{"name","Test LAN level"},{"data","example-level-data"},{"api_version_id","500"}}).dump();
    {
        Service server(dir);
        assert(server.ready());
        auto upload=server.request("PUT","/api/local/upload",payload,"501");
        assert(upload.status==200);
        id=Json::parse(upload.body).at("level_id");
        assert(Json::parse(server.request("PUT","/api/local/upload",payload,"501").body).at("level_id")==id);
        const auto page=Json::parse(server.request("GET","/levels.json?metadata=true&page=0&page_size=100","","501").body);
        assert(page.at("total")==1&&page.at("levels").at(id).at("api_version_id")=="501");
        assert(!page.at("levels").at(id).contains("data"));
        assert(Json::parse(server.request("GET","/levels/"+id+"/data.json","","501").body)=="example-level-data");
        assert(server.request("GET","/levels/"+id+"/data.json","","500").status==426);
        assert(server.request("DELETE","/levels/"+id+".json","","501").status==403);
        assert(server.request("PUT","/levels/"+id+".json",payload,"501").status==403);
        assert(server.request("POST","/api/auth/login","{}","501").status==403);
        assert(server.request("GET","/levels.json?page_size=0","","501").status==400);
        assert(server.request("GET","/levels.json?metadata=true&page=0&q=nonexistent","","501").status==200);
        assert(!server.share("http://0.0.0.0:8080"));
        assert(!server.share("https://127.0.0.1:8080"));
        assert(server.request("GET","/health","","501").status==200);
    }
    {
        Service server(dir);
        assert(Json::parse(server.request("GET","/levels/"+id+"/data.json","","501").body)=="example-level-data");
        if(argc>1) {
            assert(server.share(std::string("http://127.0.0.1:")+argv[1]));
            std::cout<<"READY"<<std::endl;
            std::string stop;
            std::getline(std::cin,stop);
            assert(server.share(""));
        }
    }
    fs::remove_all(dir);
    std::cout<<"Integrated server tests passed\n";
}
