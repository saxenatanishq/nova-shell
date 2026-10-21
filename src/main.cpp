#include<iostream>
#include<string>
#include<vector>
#include "builtin.hpp"
#include "executor.hpp"
#include "parser.hpp"
#include "utils.hpp"



int main() {
  // Flush after every std::cout / std:cerr
  std::cout << std::unitbuf;
  std::cerr << std::unitbuf;
  
  init_path_cache();
  const char* hist_file = std::getenv("HISTFILE");
  if (hist_file == nullptr) {
      setenv("HISTFILE", "history.txt", 0);
      hist_file = "history.txt";
  }
  load_history(hist_file);

  termios orig_termios;
  enableRawMode(orig_termios);

  int status = 0;

  std::string a;
  a.reserve(64);

  while(true){
    update_background_jobs();
    std::cout << "$ ";
    a.clear();

    handle_auto_complete(a);
    history_cmds.push_back(a);
    std::vector<std::string> cmds = parse(a);

    if(cmds.empty()) continue;

    std::vector<std::span<std::string>> list_cmds = split_commands(cmds);
    for(size_t i=0;i<list_cmds.size()-1;i++){
      int job_number;
      if(free_job_nos.empty()){
        job_number = occupied_job_nos.size()+1;
        occupied_job_nos.insert(job_number);
      }else{
        auto it = free_job_nos.begin();
        job_number = *it;
        occupied_job_nos.insert(*it);
        free_job_nos.erase(it);
      }
      handle_job(list_cmds[i], job_number, status);
      if(status) break;
    }
    if(status) break;
    status = handle_cmds(list_cmds.back(), true);
    if(status) break;
  }

  write_history(hist_file,false);

  disableRawMode(orig_termios);
  return 0;
}