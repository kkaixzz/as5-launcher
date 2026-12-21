// Read-only import of an explicitly supplied games.json file.
// This never enumerates protected console directories or changes console data.
#include "game_import.h"
#include "json_mini.h"
#include <stdio.h>
#include <ctype.h>
#include <string.h>

static const char* IMPORT_PATH = "/data/AS5/library/games.json";
static bool validId(const std::string& id) {
    if (id.size() != 9) return false;
    for (size_t i=0;i<id.size();i++) {
        unsigned char c=(unsigned char)id[i];
        if (i<4 ? !isupper(c) : !isdigit(c)) return false;
    }
    return true;
}
static std::string safeText(const std::string& s, size_t max) {
    std::string o;
    for (unsigned char c : s) if (c >= 32 && c != 127) o += (char)c;
    if (o.size()>max) o.resize(max);
    return o;
}
int importGameJson(std::vector<AppEntry>& out, std::map<std::string, unsigned long long>& sizes, std::string& note) {
    FILE* f=fopen(IMPORT_PATH,"rb");
    if(!f) { note="not found at "+std::string(IMPORT_PATH); return 0; }
    if(fseek(f,0,SEEK_END)!=0) { fclose(f); note="could not size JSON file"; return 0; }
    long n=ftell(f);
    if(n<=0 || n>(4<<20)) { fclose(f); note="JSON must be between 1 byte and 4 MB"; return 0; }
    rewind(f);
    std::string raw((size_t)n,'\0');
    size_t got=fread(&raw[0],1,(size_t)n,f); fclose(f);
    if(got!=(size_t)n) { note="could not read complete JSON file"; return 0; }
    as5::json::Value root; std::string error;
    if(!as5::json::parse(raw,root,error)) { note="invalid JSON: "+error; return 0; }
    const as5::json::Value* games=root.get("games");
    if(!games || games->type!=as5::json::Value::ARR) { note="expected a top-level games array"; return 0; }
    int added=0, skipped=0;
    for(const auto& item:games->arr) {
        if(item.type!=as5::json::Value::OBJ) { skipped++; continue; }
        std::string id=item.str("title_id");
        if(id.empty()) id=item.str("id");
        for(char& c:id) c=(char)toupper((unsigned char)c);
        const as5::json::Value* installed=item.get("installed");
        if(!validId(id) || (installed && installed->type==as5::json::Value::BOOL && !installed->b)) { skipped++; continue; }
        std::string name=safeText(item.str("title"),128);
        std::string category=safeText(item.str("category"),4);
        std::string version=safeText(item.str("version"),16);
        bool found=false;
        for(auto& a:out) if(a.id==id) {
            if(a.name.empty() && !name.empty()) a.name=name;
            if(a.category.empty() && !category.empty()) a.category=category;
            if(a.version.empty() && !version.empty()) a.version=version;
            a.installedVerified=true;
            found=true; break;
        }
        if(!found) {
            AppEntry a; a.id=id; a.name=name; a.category=category; a.version=version;
            a.installedVerified=true;
            out.push_back(std::move(a)); added++;
        }
        const as5::json::Value* sz=item.get("size_bytes");
        if(sz && sz->type==as5::json::Value::NUM && sz->n>0 && sz->n<9.0e15)
            sizes[id]=(unsigned long long)sz->n;
    }
    note=std::to_string(added)+" new title(s), "+std::to_string(skipped)+" invalid/disabled row(s)";
    return added;
}
