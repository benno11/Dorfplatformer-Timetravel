#pragma once
#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>
#include <functional>
#include <initializer_list>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace MenuScript {
using Row = std::map<std::string, std::string>;
using Tables = std::map<std::string, std::vector<Row>>;
struct Line { int lineNo = 0; std::string text; std::vector<std::string> parts; };
// The reserved destination is not a .menu file. Both spellings leave the entire menu stack.
inline bool isExitAction(const std::string& command,const std::string& target) {
    return command=="exit" || (command=="menu" && target=="exit");
}
inline std::string substitute(std::string value, const Row& fields) {
    for (const auto& field : fields) {
        const auto key = "${" + field.first + "}";
        size_t at = 0;
        while ((at = value.find(key, at)) != std::string::npos) {
            value.replace(at, key.size(), field.second); at += field.second.size();
        }
    }
    return value;
}
// Resolve the final context placeholders once. Unknown names render as empty
// strings; replacement data is never scanned as new placeholders.
inline std::string resolveVariables(const std::string& input,
        const std::function<std::string(const std::string&)>& lookup) {
    std::string result;
    size_t cursor = 0;
    while (cursor < input.size()) {
        const auto start = input.find("${", cursor);
        if (start == std::string::npos) { result += input.substr(cursor); break; }
        result += input.substr(cursor, start - cursor);
        const auto end = input.find('}', start + 2);
        if (end == std::string::npos) { result += input.substr(start); break; }
        result += lookup(input.substr(start + 2, end - start - 2));
        cursor = end + 1;
    }
    return result;
}
inline std::vector<Line> parse(const std::string& text) {
    std::vector<Line> result;
    std::istringstream input(text); std::string source; int number = 0;
    while (std::getline(input, source)) {
        ++number; std::string token; bool quoted = false, started = false;
        Line line{number, source, {}};
        for (size_t i = 0; i < source.size(); ++i) {
            const char ch = source[i];
            if (quoted && ch == '\\' && i + 1 < source.size() && source[i + 1] == '\"') {
                token.push_back('\"'); ++i; started = true;
            } else if (ch == '\"') { quoted = !quoted; started = true; }
            else if (!quoted && std::isspace(static_cast<unsigned char>(ch))) {
                if (started) { line.parts.push_back(token); token.clear(); started = false; }
            } else { token.push_back(ch); started = true; }
        }
        if (started) line.parts.push_back(token);
        if (!line.parts.empty() && !line.parts[0].empty() && line.parts[0][0] != '#') result.push_back(std::move(line));
    }
    return result;
}

// Shared script fragments keep navigation in .menu files. Names stay inside
// the menu directory and recursion is bounded to reject include cycles.
inline std::vector<Line> include(const std::vector<Line>& source,
        const std::function<std::string(const std::string&)>& load, int depth=0) {
    if(depth>8)throw std::runtime_error("MenuScript include depth exceeded");
    std::vector<Line> result;
    for(const auto& line:source){
        if(line.parts[0]!="include"){result.push_back(line);continue;}
        if(line.parts.size()!=2 || line.parts[1].empty() ||
            !std::all_of(line.parts[1].begin(),line.parts[1].end(),[](unsigned char c){return std::isalnum(c)||c=='_'||c=='-';}))
            throw std::runtime_error("Invalid MenuScript include name");
        const auto text=load(line.parts[1]);
        if(text.empty())throw std::runtime_error("Missing MenuScript include: "+line.parts[1]);
        auto fragment=include(parse(text),load,depth+1);
        result.insert(result.end(),fragment.begin(),fragment.end());
        if(result.size()>20000)throw std::runtime_error("MenuScript include row limit exceeded");
    }
    return result;
}

// Decorative images share menu layout, but never participate in control input.
enum class ItemKind { Text, Button, Slider, Image };
inline bool interactive(ItemKind kind) {
    return kind == ItemKind::Button || kind == ItemKind::Slider;
}
inline bool isAssetImage(const std::string& source) {
    return source.rfind("assets/",0)==0 && source.size()>7;
}
inline bool validImageSource(const std::string& source) {
    if(source.empty() || source.find_first_of("\\:")!=std::string::npos) return false;
    if(source.find('/')==std::string::npos) return source!="." && source!="..";
    if(!isAssetImage(source)) return false;
    std::istringstream path(source); std::string part;
    while(std::getline(path,part,'/')) if(part.empty() || part=="." || part=="..") return false;
    return source.back()!='/';
}
struct Image {
    std::string id, source, liteSource;
    int width=0, height=0;
    bool valid() const { return width>0 && height>0 && !source.empty(); }
    const std::string& sourceFor(bool lite) const {
        return lite && !liteSource.empty()?liteSource:source;
    }
};
inline Image parseImage(const std::vector<std::string>& p) {
    if(p.size()<5 || p.size()>6 || p[0]!="image" || p[1].empty() ||
       !validImageSource(p[2]) || (p.size()==6 && !validImageSource(p[5]))) return {};
    auto dimension=[](const std::string& value) {
        if(value.empty()) return 0;
        int n=0;
        for(unsigned char c:value) {
            if(c<'0' || c>'9') return 0;
            n=n*10+c-'0';
            if(n>4096) return 0;
        }
        return n;
    };
    Image image{p[1],p[2],p.size()==6?p[5]:"",dimension(p[3]),dimension(p[4])};
    return image.valid()?image:Image{};
}
struct ImageRect { int x=0,y=0,w=0,h=0; };
inline ImageRect fitImage(ImageRect bounds,float width,float height) {
    if(bounds.w<=0 || bounds.h<=0 || !(width>0) || !(height>0) ||
       !std::isfinite(width) || !std::isfinite(height)) return {};
    const double scale=std::min(bounds.w/double(width),bounds.h/double(height));
    const int w=std::clamp(int(std::lround(width*scale)),1,bounds.w);
    const int h=std::clamp(int(std::lround(height*scale)),1,bounds.h);
    return {bounds.x+(bounds.w-w)/2,bounds.y+(bounds.h-h)/2,w,h};
}

// Static presentation for animated menus. The .menu owns labels, destinations,
// sprites and measurements; C++ retains the animation and game action handlers.
struct Control { std::string label, action, target, sprite; };
struct View {
    std::string title;
    Row values;
    std::map<std::string, Control> controls;
    std::map<std::string, Image> images;
    std::vector<std::string> order;
    std::vector<std::string> ordered(std::initializer_list<const char*> ids) const {
        std::vector<std::string> result;
        for (const auto& id : order)
            for (const auto* allowed : ids) if (id == allowed) result.push_back(id);
        for (const auto* id : ids) if (std::find(result.begin(), result.end(), id) == result.end()) result.push_back(id);
        return result;
    }
    const std::string& text(const std::string& key) const {
        static const std::string empty;
        const auto found=values.find(key); return found==values.end()?empty:found->second;
    }
    float number(const std::string& key) const {
        try { const float value=std::stof(text(key)); return std::isfinite(value)?std::clamp(value,0.0f,4096.0f):0.0f; } catch (...) { return 0; }
    }
    const Image& image(const std::string& id) const {
        static const Image empty;
        const auto found=images.find(id); return found==images.end()?empty:found->second;
    }
    const Control& control(const std::string& id) const {
        static const Control empty;
        const auto found=controls.find(id); return found==controls.end()?empty:found->second;
    }
};
inline View view(const std::string& source) {
    View result;
    for (const auto& line:parse(source)) {
        const auto& p=line.parts;
        if(p[0]=="title"&&p.size()>1)result.title=p[1];
        if(p[0]=="set"&&p.size()>2)result.values[p[1]]=p[2];
        if(p[0]=="image") {
            auto image=parseImage(p);
            if(image.valid()) result.images[image.id]=image;
        }
        if(p[0]=="control"&&p.size()>=4){
            if(!result.controls.count(p[1]))result.order.push_back(p[1]);
            result.controls[p[1]]={p[2],p[3],p.size()>4?p[4]:"",p.size()>5?p[5]:""};
        }
    }
    return result;
}

// Expand tokenized data, never reparse server/mod/user strings as script code.
inline std::vector<Line> expand(const std::vector<Line>& source, const Tables& tables,
        const std::function<bool(const std::string&)>& condition) {
    std::vector<Line> output;
    Row scriptValues;
    std::function<void(size_t,size_t,const Row&,int)> block;
    block = [&](size_t first, size_t last, const Row& fields, int depth) {
        if (depth > 32) throw std::runtime_error("MenuScript nesting limit exceeded");
        for (size_t i = first; i < last; ++i) {
            const auto& parts = source[i].parts;
            if (parts.empty()) continue;
            const auto& op = parts[0];
            if (op == "foreach" || op == "when") {
                if (parts.size() != 2) throw std::runtime_error("MenuScript block needs one argument");
                const auto end = op == "foreach" ? "endfor" : "endwhen";
                size_t close = i + 1, otherwise = last; int nesting = 1;
                for (; close < last; ++close) {
                    const auto& p = source[close].parts;
                    if (p.empty()) continue;
                    if (p[0] == op) ++nesting;
                    if (p[0] == end && --nesting == 0) break;
                    if (op == "when" && p[0] == "otherwise" && nesting == 1) otherwise = close;
                }
                if (close == last) throw std::runtime_error("Unclosed MenuScript block");
                if (op == "foreach") {
                    const auto found = tables.find(substitute(parts[1], fields));
                    if (found != tables.end()) for (const auto& row : found->second) {
                        Row scope = fields;
                        for (const auto& field : row) scope["row." + field.first] = field.second;
                        block(i + 1, close, scope, depth + 1);
                    }
                } else {
                    const auto local = fields.find(parts[1]);
                    const auto scripted = scriptValues.find(parts[1]);
                    auto truthy = [](const std::string& value) {
                        return !value.empty() && value != "0" && value != "false" && value != "off" && value != "no" && value != "null";
                    };
                    const bool yes = local != fields.end() ? truthy(local->second) :
                        scripted != scriptValues.end() ? truthy(scripted->second) : condition(parts[1]);
                    if (yes) block(i + 1, std::min(otherwise, close), fields, depth + 1);
                    else if (otherwise < close) block(otherwise + 1, close, fields, depth + 1);
                }
                i = close;
            } else {
                if (op == "endfor" || op == "endwhen" || op == "otherwise")
                    throw std::runtime_error("Unexpected MenuScript block terminator");
                auto line = source[i];
                for (auto& token : line.parts) token = substitute(token, fields);
                if (op == "set" && line.parts.size() >= 3) scriptValues[line.parts[1]] = substitute(line.parts[2], scriptValues);
                output.push_back(std::move(line));
                if (output.size() > 20000) throw std::runtime_error("MenuScript row limit exceeded");
            }
        }
    };
    block(0, source.size(), {}, 0);
    return output;
}
}
