// Winsock must precede any Windows headers.
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#include "IntegratedLevelServer.h"
#include "LocalServerSettings.h"
#include "monocypher.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cctype>
#include <ctime>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <thread>
#include <vector>

namespace IntegratedLevelServer {
namespace {
using Json=nlohmann::json;
namespace fs=std::filesystem;
using Clock=std::chrono::steady_clock;
constexpr size_t maxBody=2*1024*1024, maxHeader=16*1024, maxLevels=100;
constexpr const char* owner="LocalGuest";
constexpr const char* prefix="LocalGuest-";
#ifdef _WIN32
using Socket=SOCKET;
constexpr Socket invalid=INVALID_SOCKET;
void closeSocket(Socket s) { if(s!=invalid) closesocket(s); }
bool nonblocking(Socket s) { u_long enabled=1;return ioctlsocket(s,FIONBIO,&enabled)==0; }
#else
using Socket=int;
constexpr Socket invalid=-1;
void closeSocket(Socket s) { if(s!=invalid) close(s); }
bool nonblocking(Socket s) { const int flags=fcntl(s,F_GETFL,0);return flags>=0 && fcntl(s,F_SETFL,flags|O_NONBLOCK)==0; }
#endif
Response json(int code,const Json& value) {return {code,value.dump()};}
Response error(int code,const std::string& message) {return json(code,{{"error",{{"message",message}}}});}
bool hexId(const std::string& s) {
    return s.size()==64 && std::all_of(s.begin(),s.end(),[](char ch){return (ch>='0'&&ch<='9')||(ch>='a'&&ch<='f');});
}
bool levelId(const std::string& s) {return s.rfind(prefix,0)==0 && hexId(s.substr(11));}
std::string hash(const std::string& name,const std::string& data) {
    const auto input=Json::array({name,data}).dump();
    std::array<uint8_t,32> bytes{};
    crypto_blake2b(bytes.data(),bytes.size(),reinterpret_cast<const uint8_t*>(input.data()),input.size());
    std::string out;
    for(auto byte:bytes) {out+="0123456789abcdef"[byte>>4];out+="0123456789abcdef"[byte&15];}
    return out;
}
std::string version(const std::string& value) {
    if(value.empty()||value.size()>32||!std::all_of(value.begin(),value.end(),[](char ch){return ch>='0'&&ch<='9';})) return {};
    const auto start=value.find_first_not_of('0');
    return start==std::string::npos?std::string{}:value.substr(start);
}
bool newer(const std::string& a,const std::string& b) {return a.size()!=b.size()?a.size()>b.size():a>b;}
std::string lower(std::string s) {for(auto& ch:s) ch=char(std::tolower(static_cast<unsigned char>(ch)));return s;}
std::string trim(std::string s) {
    auto from=s.find_first_not_of(" \t\r\n");
    return from==std::string::npos?std::string{}:s.substr(from,s.find_last_not_of(" \t\r\n")-from+1);
}
bool decode(const std::string& s,std::string& out) {
    auto digit=[](char ch)->int {if(ch>='0'&&ch<='9')return ch-'0';ch=char(std::tolower(static_cast<unsigned char>(ch)));return ch>='a'&&ch<='f'?10+ch-'a':-1;};
    out.clear();
    for(size_t i=0;i<s.size();++i) {
        char ch=s[i];
        if(ch=='%') {if(i+2>=s.size())return false;int a=digit(s[i+1]),b=digit(s[i+2]);if(a<0||b<0)return false;ch=char(a*16+b);i+=2;}
        else if(ch=='+')ch=' ';
        if(ch=='\0')return false;
        out+=ch;
    }
    return true;
}
bool queryMap(const std::string& target,std::string& path,std::map<std::string,std::string>& query) {
    if(target.empty()||target.front()!='/'||target.size()>4096||target.find('#')!=std::string::npos)return false;
    const auto mark=target.find('?');path=target.substr(0,mark);
    if(mark==std::string::npos)return true;
    std::istringstream input(target.substr(mark+1));std::string pair;
    while(std::getline(input,pair,'&')) {
        auto sep=pair.find('=');std::string key,val;
        if(!decode(pair.substr(0,sep),key)||!decode(sep==std::string::npos?"":pair.substr(sep+1),val)||!query.emplace(key,val).second)return false;
    }
    return true;
}
bool number(const std::string& s,size_t maximum,size_t& result) {
    if(s.empty()||s.size()>12)return false;
    result=0;
    for(char ch:s){if(ch<'0'||ch>'9'||result>(maximum-size_t(ch-'0'))/10)return false;result=result*10+size_t(ch-'0');}
    return result<=maximum;
}
std::string buildFromAgent(const std::string& agent) {
    if(agent.rfind("DF-New/",0)!=0)return {};
    auto mark=agent.find("(build/");
    if(mark==std::string::npos)return {};
    auto stop=agent.find(')',mark+7);
    if(stop==std::string::npos)return {};
    return version(agent.substr(mark+7,stop-mark-7));
}
Json readFile(const fs::path& path) {
    std::error_code ec;
    if(!fs::is_regular_file(fs::symlink_status(path,ec))||ec||fs::file_size(path,ec)>maxBody+4096||ec)return {};
    std::ifstream in(path,std::ios::binary);
    if(!in)return {};
    return Json::parse(in,nullptr,false);
}
bool waitSocket(Socket socket,bool writing,Clock::time_point deadline,const std::atomic<bool>& stopping) {
#ifndef _WIN32
    if(socket<0||socket>=FD_SETSIZE)return false;
#endif
    while(!stopping.load()&&Clock::now()<deadline) {
        fd_set set;FD_ZERO(&set);FD_SET(socket,&set);
        timeval timeout{0,100000};
#ifdef _WIN32
        const int nfds=0;
#else
        const int nfds=socket+1;
#endif
        const int ready=select(nfds,writing?nullptr:&set,writing?&set:nullptr,nullptr,&timeout);
        if(ready>0)return true;
        if(ready<0)return false;
    }
    return false;
}
bool receive(Socket socket,std::string& output,size_t max,Clock::time_point deadline,const std::atomic<bool>& stopping) {
    if(output.size()>=max||!waitSocket(socket,false,deadline,stopping))return false;
    char buf[8192];
    int n=recv(socket,buf,int(std::min(sizeof(buf),max-output.size())),0);
    if(n<=0)return false;
    output.append(buf,size_t(n));return true;
}
void sendAll(Socket socket,const std::string& bytes,Clock::time_point deadline,const std::atomic<bool>& stopping) {
    size_t off=0;
    while(off<bytes.size()&&waitSocket(socket,true,deadline,stopping)) {
#ifdef MSG_NOSIGNAL
        constexpr int flags=MSG_NOSIGNAL;
#else
        constexpr int flags=0;
#endif
        int n=send(socket,bytes.data()+off,int(std::min(size_t(65536),bytes.size()-off)),flags);
        if(n<=0)return;
        off+=size_t(n);
    }
}
const char* reason(int code) {
    switch(code){case 200:return "OK";case 400:return "Bad Request";case 403:return "Forbidden";case 404:return "Not Found";
        case 409:return "Conflict";case 413:return "Payload Too Large";case 426:return "Upgrade Required";case 503:return "Unavailable";default:return "Error";}
}
struct Request {
    std::string method,target,body,build;
};
bool receiveRequest(Socket socket,const std::string& bind,Request& request,const std::atomic<bool>& stopping) {
    std::string raw;
    const auto deadline=Clock::now()+std::chrono::seconds(5);
    size_t end=std::string::npos;
    while((end=raw.find("\r\n\r\n"))==std::string::npos)
        if(!receive(socket,raw,maxHeader,deadline,stopping))return false;
    if(end>maxHeader)return false;
    std::istringstream headers(raw.substr(0,end));
    std::string line,protocol,extra;
    if(!std::getline(headers,line))return false;
    std::istringstream first(trim(line));
    if(!(first>>request.method>>request.target>>protocol)||first>>extra||(protocol!="HTTP/1.1"&&protocol!="HTTP/1.0"))return false;
    std::map<std::string,std::string> fields;
    while(std::getline(headers,line)) {
        auto colon=line.find(':');if(colon==std::string::npos)return false;
        auto name=lower(trim(line.substr(0,colon)));
        if(name.empty()||!fields.emplace(name,trim(line.substr(colon+1))).second)return false;
    }
    if(LocalServer::normalizeLan(fields["host"])!=bind||fields.count("transfer-encoding"))return false;
    const auto auth=fields["authorization"];
    if(!auth.empty()&&auth!="Bearer")return false;
    size_t length=0;
    auto size=fields.find("content-length");
    if(size!=fields.end()&&!number(size->second,maxBody,length))return false;
    if(request.method=="PUT"&&(size==fields.end()||fields["content-type"].rfind("application/json",0)!=0))return false;
    if(request.method!="PUT"&&length!=0)return false;
    const size_t bodyStart=end+4;
    if(raw.size()>bodyStart+length)return false;
    while(raw.size()<bodyStart+length)
        if(!receive(socket,raw,bodyStart+length,deadline,stopping))return false;
    request.body=raw.substr(bodyStart,length);
    request.build=buildFromAgent(fields["user-agent"]);
    return true;
}
}

struct Service::Impl {
    fs::path directory;
    std::map<std::string,Json> entries; // metadata only; level bodies stay on disk
    mutable std::mutex storeMutex;
    bool available=false;
    mutable std::mutex listenerMutex;
    std::atomic<bool> stopping{false};
    std::thread thread;
    Socket listener=invalid;
    std::string bound,statusText="On-device server ready";
#ifdef _WIN32
    bool winsock=false;
#endif
    explicit Impl(const fs::path& path):directory(path) {
        std::error_code ec;fs::create_directories(directory,ec);
        available=!ec&&fs::is_directory(directory,ec)&&!ec;
        if(!available){statusText="Could not open integrated server storage.";return;}
        for(fs::directory_iterator it(directory,fs::directory_options::skip_permission_denied,ec),end;!ec&&it!=end;it.increment(ec)) {
            const auto path=it->path();
            if(path.extension()!=".json"||!levelId(path.stem().string()))continue;
            try {
                auto data=readFile(path);
                if(!data.is_object()||!data.contains("data")||!data["data"].is_string()||
                    !data.contains("name")||!data["name"].is_string()||!data.contains("api_version_id")||
                    !data["api_version_id"].is_string()||version(data["api_version_id"].get<std::string>()).empty()||
                    data.value("level_id",std::string{})!=path.stem().string())continue;
                data.erase("data");entries.emplace(path.stem().string(),std::move(data));
            } catch(...) {}
            if(entries.size()>=maxLevels)break;
        }
    }
    ~Impl(){stop();}
    void stop() {
        stopping.store(true);
        if(thread.joinable())thread.join();
        closeSocket(listener);listener=invalid;bound.clear();
#ifdef _WIN32
        if(winsock){WSACleanup();winsock=false;}
#endif
    }
    Response handle(const std::string& method,const std::string& target,const std::string& body,const std::string& build) {
        std::lock_guard<std::mutex> lock(storeMutex);
        if(!available)return error(503,"Integrated server storage unavailable.");
        std::string path;std::map<std::string,std::string> query;
        if(!queryMap(target,path,query))return error(400,"Invalid request.");
        if(body.size()>maxBody)return error(413,"Request too large.");
        const auto client=version(build);
        if(method=="PUT"&&path=="/api/local/upload") {
            auto input=Json::parse(body,nullptr,false);
            if(!input.is_object()||!input.contains("name")||!input["name"].is_string()||
               !input.contains("data")||!input["data"].is_string())return error(400,"Invalid level.");
            for(const auto* key:{"difficulty","downloads","likes","dislikes","download_url","link_id"})
                if(input.contains(key))return error(403,"Level stats are server-owned.");
            const auto name=trim(input["name"].get<std::string>()),data=input["data"].get<std::string>();
            if(name.empty()||name.size()>160||trim(data).empty()||data.size()>maxBody-4096)return error(400,"Invalid level name or data.");
            const auto ver=client.empty()?(input.contains("api_version_id")&&input["api_version_id"].is_string()?version(input["api_version_id"].get<std::string>()):std::string{}):client;
            if(ver.empty())return error(400,"Invalid build ID.");
            const auto digest=hash(name,data),id=std::string(prefix)+digest,link="/downloads/"+digest;
            if(entries.count(id))return json(200,{{"level_id",id},{"owner",owner},{"ok",true},{"download_url",link}});
            if(entries.size()>=maxLevels)return error(409,"Integrated server level limit reached (100).");
            Json metadata={{"level_id",id},{"name",name},{"owner",owner},{"difficulty",nullptr},
                {"api_version_id",ver},{"uploaded_at",std::time(nullptr)},{"downloads",0},{"likes",0},{"dislikes",0},{"download_url",link}};
            auto record=metadata;record["data"]=data;
            const auto dest=directory/(id+".json"),tmp=directory/(id+".tmp");
            std::error_code ec;
            if(fs::exists(fs::symlink_status(dest,ec))||fs::is_symlink(fs::symlink_status(tmp,ec)))return error(409,"Level file already exists.");
            {std::ofstream out(tmp,std::ios::binary|std::ios::trunc);out<<record.dump();out.flush();if(!out)return error(503,"Could not save level.");}
            ec.clear();fs::rename(tmp,dest,ec);
            if(ec){std::error_code ignored;fs::remove(tmp,ignored);return error(503,"Could not save level.");}
            entries.emplace(id,std::move(metadata));
            return json(200,{{"level_id",id},{"owner",owner},{"ok",true},{"download_url",link}});
        }
        if(method!="GET")return error(403,"Guest server supports only browsing and append-only uploads.");
        if(path=="/health")return json(200,{{"status","ok"},{"api_version",1},{"local_guest",true},{"integrated",true}});
        if(path=="/api.json")return json(200,{{"name","Dorfplatformer integrated server"},{"api_version_id",1},{"auth","none (local guest)"},{"local_guest",true},{"integrated",true}});
        auto compatible=[&](const Json& value){return client.empty()||!newer(value.at("api_version_id").get<std::string>(),client);};
        if(path=="/levels.json"||path=="/api/discover") {
            size_t page=0,size=10;
            if((query.count("page")&&!number(query["page"],2147483647,page))||
                (query.count("page_size")&&(!number(query["page_size"],100,size)||size==0)))return error(400,"Invalid pagination.");
            const bool paged=path=="/api/discover"||query.count("page")||query.count("page_size")||query.count("q")||query.count("filter")||query.count("author");
            const auto filter=query.count("filter")?query["filter"]:"all";
            if(filter!="all"&&filter!="unrated"&&filter!="easy"&&filter!="medium"&&filter!="hard")return error(400,"Unknown filter.");
            const auto search=lower(query["q"]),author=lower(query["author"]);
            std::vector<std::string> ids;
            if((filter=="all"||filter=="unrated")&&(author.empty()||author==lower(owner))) {
                for(const auto& item:entries)
                    if(compatible(item.second)&&(search.empty()||lower(item.first).find(search)!=std::string::npos||
                        lower(item.second.at("name").get<std::string>()).find(search)!=std::string::npos||lower(owner).find(search)!=std::string::npos))ids.push_back(item.first);
            }
            const auto count=std::max(size_t(1),(ids.size()+size-1)/size);
            page=std::min(page,count-1);
            Json levels=Json::object();
            const auto from=paged?page*size:0,to=paged?std::min(ids.size(),from+size):ids.size();
            for(size_t i=from;i<to;++i) {
                if(query["shallow"]=="true")levels[ids[i]]=true;
                // Always return metadata for lists to bound response size.
                else levels[ids[i]]=entries.at(ids[i]);
            }
            return paged?json(200,{{"levels",levels},{"page",page},{"page_count",count},{"page_size",size},{"total",ids.size()}}):json(200,levels);
        }
        std::string id;bool dataOnly=false,download=false;
        if(path.rfind("/levels/",0)==0) {
            auto suffix=path.substr(8);
            if(suffix.size()>10&&suffix.compare(suffix.size()-10,10,"/data.json")==0){id=suffix.substr(0,suffix.size()-10);dataOnly=true;}
            else if(suffix.size()>5&&suffix.compare(suffix.size()-5,5,".json")==0)id=suffix.substr(0,suffix.size()-5);
        } else if(path.rfind("/downloads/",0)==0&&hexId(path.substr(11))) {id=std::string(prefix)+path.substr(11);download=true;}
        if(!levelId(id)||!entries.count(id))return error(404,"Level not found.");
        if(!compatible(entries.at(id)))return error(426,"This level requires a newer game build.");
        auto record=readFile(directory/(id+".json"));
        if(!record.is_object()||!record.contains("data")||!record["data"].is_string())return error(503,"Level file unavailable.");
        if(download)return {200,record["data"].get<std::string>(),"application/octet-stream"};
        return json(200,dataOnly?record["data"]:record);
    }
    Response safeHandle(const std::string& method,const std::string& target,const std::string& body,const std::string& build) {
        try{return handle(method,target,body,build);}
        catch(...){return error(500,"Integrated server request failed.");}
    }
    void run(Socket listening,std::string bind) {
        while(!stopping.load()) {
            if(!waitSocket(listening,false,Clock::now()+std::chrono::milliseconds(200),stopping))continue;
            sockaddr_in peer{};
#ifdef _WIN32
            int len=sizeof(peer);
#else
            socklen_t len=sizeof(peer);
#endif
            const auto client=accept(listening,reinterpret_cast<sockaddr*>(&peer),&len);
            if(client==invalid)continue;
            char address[INET_ADDRSTRLEN]{};
            const bool permitted=inet_ntop(AF_INET,&peer.sin_addr,address,sizeof(address))&&
                !LocalServer::normalizeLan(address).empty()&&nonblocking(client);
            if(permitted) {
#ifdef SO_NOSIGPIPE
                int yes=1;setsockopt(client,SOL_SOCKET,SO_NOSIGPIPE,reinterpret_cast<const char*>(&yes),sizeof(yes));
#endif
                try {
                    Request request;
                    const auto response=receiveRequest(client,bind,request,stopping)?
                        safeHandle(request.method,request.target,request.body,request.build):error(400,"Invalid local HTTP request.");
                    const std::string header="HTTP/1.1 "+std::to_string(response.status)+" "+reason(response.status)+"\r\nContent-Type: "+
                        response.contentType+"\r\nContent-Length: "+std::to_string(response.body.size())+
                        "\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nConnection: close\r\n\r\n";
                    const auto deadline=Clock::now()+std::chrono::seconds(5);
                    sendAll(client,header,deadline,stopping);sendAll(client,response.body,deadline,stopping);
                }catch(...){}
            }
            closeSocket(client);
        }
    }
    bool share(const std::string& requested) {
        std::lock_guard<std::mutex> lock(listenerMutex);
        if(!available)return false;
        if(requested==bound&&!bound.empty()&&thread.joinable())return true;
        stop();
        if(requested.empty()){statusText="On-device server ready (LAN sharing off).";return true;}
        const auto url=LocalServer::normalizeLan(requested);
        if(url.empty()){statusText="Invalid LAN address. On-device server remains ready.";return false;}
#ifdef _WIN32
        WSADATA data{};
        if(WSAStartup(MAKEWORD(2,2),&data)!=0){statusText="LAN networking unavailable. On-device server remains ready.";return false;}
        winsock=true;
#endif
        listener=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
        if(listener!=invalid) {
            int yes=1;
#ifdef _WIN32
            setsockopt(listener,SOL_SOCKET,SO_EXCLUSIVEADDRUSE,reinterpret_cast<const char*>(&yes),sizeof(yes));
#else
            setsockopt(listener,SOL_SOCKET,SO_REUSEADDR,reinterpret_cast<const char*>(&yes),sizeof(yes));
#endif
            const auto colon=url.find(':',7);
            sockaddr_in address{};address.sin_family=AF_INET;
            address.sin_port=htons(static_cast<uint16_t>(std::stoi(url.substr(colon+1))));
            if(inet_pton(AF_INET,url.substr(7,colon-7).c_str(),&address.sin_addr)==1&&nonblocking(listener)&&
                bind(listener,reinterpret_cast<sockaddr*>(&address),sizeof(address))==0&&listen(listener,8)==0) {
                stopping.store(false);bound=url;
                try{thread=std::thread([this,s=listener,url]{run(s,url);});statusText="Sharing on "+url;return true;}catch(...){}
            }
        }
        stop();statusText="Could not bind LAN address. On-device server remains ready.";return false;
    }
};

Service::Service(const fs::path& path):impl(std::make_unique<Impl>(path)){}
Service::~Service()=default;
Response Service::request(const std::string& method,const std::string& target,const std::string& body,const std::string& build) {
    return impl->safeHandle(method,target,body,build);
}
bool Service::share(const std::string& url){return impl->share(url);}
bool Service::ready() const{return impl->available;}
std::string Service::status() const {std::lock_guard<std::mutex> lock(impl->listenerMutex);return impl->statusText;}
}
