#include "parser.hpp"

static std::vector<std::string> cached_path;

// getting the path vairable is apparently time consuming, so we'll cache it in the starting
// but this will cause a problem, updating the PATH variable will requrire restarting the terminal
void init_path_cache(){
  const char* path = std::getenv("PATH");
  cached_path = split_path(path);
}

const std::vector<std::string> & get_cached_path(){
  return cached_path;
}


std::vector<std::string> split_path(const char* a){
  char delim = ':';
  std::vector<std::string> paths;
  // using compiler tags, imma see if they actually make things better or not
  if(!a) [[unlikely]] {return paths;}
  paths.reserve(32);

  const char* start = a;
  for(const char*p = a;;p++){
    if(*p == ':'||*p == '\0'){
      if(p>start){
        paths.emplace_back(start,p-start);
      }
      if(*p == '\0') break;
      start = p+1;
    }
  }
  return paths;
}

std::vector<std::string> parse(std::string_view p){
  const char delim = ' ';
  std::vector<std::string> cmds;
  cmds.reserve(6);
  std::string acc;
  acc.reserve(32);

  bool double_start = false;
  bool single_start = false;

  for(size_t i=0; i < p.size(); i++){
    if(i + 1 < p.size() && p[i] == '\"' && p[i+1] == '\"') {
      i++;
      continue;
    }
    if(!double_start && i + 1 < p.size() && p[i] == '\'' && p[i+1] == '\'') {
      i++;
      continue;
    }

    if(p[i] == '\"'){
      if(single_start){
        acc += p[i];
      } else {
        if(double_start){
          double_start = false;
          if(i + 1 < p.size() && p[i+1] == delim){
            if(!acc.empty()) cmds.push_back(acc); acc = "";
          }
        } else {
          double_start = true;
        }
      }
    } else if(p[i] == '\''){
      if(double_start){
        acc += p[i];
      } else {
        if(single_start){
          single_start = false;
          if(i + 1 < p.size() && p[i+1] == delim){
            if(!acc.empty()) cmds.push_back(acc); acc = "";
          }
        } else {
          single_start = true;
        }
      }
    } else if(p[i] == delim){
      if(double_start || single_start){
        acc += p[i];
      } else {
        if(!acc.empty()){
          cmds.push_back(acc); acc = "";
        }
      }
    } else if(p[i] == '\\'){
      if(!single_start){
        if(i + 1 < p.size()) {
          if (double_start) {
            char next = p[i+1];
            if (next == '"' || next == '\\' || next == '$' || next == '`' || next == '\n') {
              acc += next;
              i++;
            } else {
              acc += p[i]; 
            }
          } else {
            acc += p[i+1];
            i++; 
          }
        } else {
          acc += p[i]; 
        }
      } else {
        acc += p[i];
      }
    } else {
      acc += p[i];
    }
  }
  
  if(!acc.empty()) cmds.push_back(acc);

  bool empty_cmd = false;

  // expanding variables
  for(auto& cmd : cmds) {

    size_t pos = cmd.find('$');
    if(pos == std::string::npos) continue;

    std::string changed_cmd;
    bool once = false;
    bool err = false;
    size_t start = 0;
    for(size_t i=0;i<cmd.size();i++){
      if(cmd[i] == '$'){
        if(!once){
          changed_cmd.append(cmd.substr(start,i-start));
          // std::cout << "Appending once = false, start=" << start << " i=" << i << std::endl;
          once = true;
        }
        std::unordered_map<std::string, std::string>::iterator it;
        if(i+1 == cmd.size()){ // only $ in the end of string
          changed_cmd.clear();
          err = true;
          break;
        }else if(cmd[i+1] == '{'){
          size_t j=i+2;
          while(j<cmd.size() && cmd[j]!='}') j++;
          if(j==cmd.size()){ // '}' was not found
            changed_cmd.clear();
            err = true;
            break;
          }else{
            it = variables.find(cmd.substr(i+2,j-i-2));
            i = j;
            start = i+1;
            once = false;
          }
          if(it != variables.end()){
            changed_cmd.append(it->second);
          }
          // if not found, then don't appaend anything
        }else{
          size_t j=i+1;
          while(j<cmd.size() && cmd[j]!='$') j++;
          it = variables.find(cmd.substr(i+1,j-i-1));
          i = j-1;
          if(it == variables.end()){ // not found in map
            changed_cmd.clear();
            err = true;
            break;
          }else{
            changed_cmd.append(it->second);
          }
        }
      }
    }
    if(!err && !once){
      changed_cmd.append(cmd.substr(start, cmd.size()-start));
    }
    if(changed_cmd.empty()) empty_cmd = true;
    cmd = std::move(changed_cmd);
  }


  if(empty_cmd) {
    std::erase_if(cmds, [](const std::string& s) { return s.empty(); });
  }

  return cmds;
}