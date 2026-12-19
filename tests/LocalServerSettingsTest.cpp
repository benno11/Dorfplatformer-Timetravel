#include "LocalServerSettings.h"
#include <cassert>
#include <sstream>
int main() {
    using namespace LocalServer;
    assert(normalize("localhost")=="http://127.0.0.1:8080");
    assert(normalize(" 192.168.1.25:9000 ")=="http://192.168.1.25:9000");
    assert(normalize("https://10.1.2.3:443/")=="https://10.1.2.3:443");
    assert(normalize("172.31.0.1")=="http://172.31.0.1:8080");
    for(const char* bad:{"8.8.8.8","172.32.0.1","0.0.0.0","example.org","127.1","127.0.0.01",
        "http://127.0.0.1:0","http://127.0.0.1:65536","http://127.0.0.1@8.8.8.8","http://127.0.0.1/path",
        "http://127.0.0.1?x","file:///tmp/level","192.168.1.1:80@evil","192.168.256.1"})
        assert(normalize(bad).empty());
    std::stringstream file;
    assert(write(file,{true,"192.168.1.25:9000"}));
    const auto loaded=read(file);
    assert(loaded.enabled && loaded.url=="http://192.168.1.25:9000");
    std::stringstream invalid("local\nhttp://1.1.1.1\n");
    assert(!read(invalid).enabled);
    std::stringstream publicMode;
    assert(write(publicMode,{false,loaded.url}));
    const auto publicPrefs=read(publicMode);
    assert(!publicPrefs.enabled && publicPrefs.url==loaded.url);
    std::stringstream integrated;
    assert(write(integrated,{true,loaded.url,true,"192.168.1.25:8080"}));
    const auto host=read(integrated);
    assert(host.enabled && host.integrated && host.activeUrl()==integratedUrl);
    assert(host.lanUrl=="http://192.168.1.25:8080");
    assert(normalizeLan("https://192.168.1.25").empty());
    std::stringstream old("local\nhttp://192.168.1.25:8080\n");
    assert(read(old).enabled);
}
