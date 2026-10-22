#include "executor.hpp"
#include "parser.hpp"
#include "builtin.hpp"
#include "utils.hpp"

std::optional<std::pair<std::string_view, std::string_view>> get_directory_and_file(std::string_view a){
  // taking a string view and returning it's subset string views, so no allocation in the function
  const size_t pos = a.rfind('/');
  if(pos!=std::string_view::npos){
    return std::make_pair(a.substr(0,pos), a.substr(pos+1));
  }
  return std::nullopt;
}

std::vector<std::string> get_all_possibles(std::string_view cmd){
  std::vector<std::string> possibles;
  possibles.reserve(32);
  std::error_code ec; // this prevents std::filesystem from throwing error and crashing the terminal

  // look inside directories
  auto res = get_directory_and_file(cmd);
  if(res.has_value()){
    auto [dir_view, file_name] = res.value();
    std::string looking_string;
    if(dir_view[0] == '~'){
      looking_string.reserve(64);
      looking_string.append(std::getenv("HOME")).append(dir_view.substr(1));
    }else{
      looking_string = std::string(dir_view);
    }
    if(fs::is_directory(looking_string, ec)){
      for(const auto& entry:fs::directory_iterator(looking_string, ec)){
        const std::string& full_path = entry.path().native();
        size_t pos = full_path.rfind('/');
        std::string_view fname = (pos == std::string::npos) ? full_path : std::string_view(full_path).substr(pos + 1);
        if(fname.starts_with(file_name)){
          std::string match;
          match.reserve(dir_view.size()+1+fname.size()+1);
          match.append(dir_view).append("/").append(fname);

          if(entry.is_regular_file(ec)){
            match.push_back(' ');
            possibles.push_back(std::move(match));
          }else if(entry.is_directory()){
            match.push_back('/');
            possibles.push_back(std::move(match));
          }
        }
      }
    }
  }


  
  // look for files & directories in the current directory

  for(const auto& entry : fs::directory_iterator(".", ec)){
    const std::string& full_path = entry.path().native();
    size_t pos = full_path.rfind('/');
    std::string_view fname = (pos == std::string::npos) ? full_path : std::string_view(full_path).substr(pos+1);
    if(fname.starts_with(cmd)){
      // check if it's a normal file
      if(entry.is_regular_file(ec)){
        std::string match;
        match.append(fname).push_back(' ');
        possibles.push_back(std::move(match));
      }else if(entry.is_directory()){
        std::string match;
        match.append(fname).push_back('/');
        possibles.push_back(std::move(match));
      }
    }
  }

  if(!cmd.empty()){
    // look for builtins
    for(const auto &b:builtins){
      if(b.starts_with(cmd)){
        possibles.push_back(b+" ");
      }
    }

    // look for executables in the chached PATH
    const auto& paths = get_cached_path();
    for(const auto& p:paths){
      for(const auto& entry: fs::directory_iterator(p, ec)){
        const std::string& full_path = entry.path().native();
        size_t pos = full_path.rfind('/');
        std::string_view fname = (pos == std::string::npos) ? full_path : std::string_view(full_path).substr(pos + 1);
        if(fname.starts_with(cmd)){
          auto perms = entry.status(ec).permissions();

          bool executable = (perms & (fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec)) != fs::perms::none;

          if(executable){
            std::string match;
            match.append(fname).push_back(' ');
            possibles.push_back(std::move(match));
          }
        }
      }
    }
  }

  std::sort(possibles.begin(),possibles.end());
  possibles.erase(std::unique(possibles.begin(), possibles.end()), possibles.end());
  return possibles;
}

std::optional<fs::directory_entry> check_for_executable_in_path(std::string_view cmd) {
  const auto& paths = get_cached_path();
  std::error_code ec;
  for(const auto& path1 : paths){
    fs::path candidate = fs::path(path1) / cmd;
    // this is another way of checking if a file is executable or not -> if it is executable, then access(filename, X_OK) returns 0
    if(access(candidate.c_str(), X_OK) == 0) {
      fs::directory_entry entry(candidate, ec);
      if(!ec && entry.is_regular_file(ec)) {
        return entry;
      }
    }
  }
  return std::nullopt;
}


void execute(fs::directory_entry &entry, std::span<std::string> cmds, bool make_fork = true) {
  // std::cout << "Executor called for " << entry.path().string() << std::endl;
  
  // helper function, bcs i don't wanna write twice lol
  auto do_exec = [&]() {
    std::vector<char*> args;
    args.resize(cmds.size() + 1);
    for(size_t i=0; i<cmds.size(); i++){
      args[i] = cmds[i].data();
    }
    args[cmds.size()] = nullptr;

    execv(entry.path().c_str(), args.data());
    perror("execv");
    _exit(1);
  };

  if(!make_fork){
    do_exec();
  }else{
    pid_t pid = fork();
    if(pid==0){
      do_exec();
    }
    waitpid(pid, nullptr, 0);
    //wait(NULL) -> these are not used for some reason
    //while(wait(NULL)!=-1 || errno!=ECHILD);
  }
}

// video to understand file descriptors = https://www.youtube.com/watch?v=5fnVr-zH-SE&list=PLfqABt5AS4FkW5mOn2Tn9ZZLLDwA3kZUY&index=14

int saved_stdout = -1;
int saved_stderr = -1;

void start_redirect(const char* filename, int redirect_type) {
  saved_stdout = dup(STDOUT_FILENO);
  saved_stderr = dup(STDERR_FILENO);

  int flags;
  // WRONLY - only reads, OCREATE - create if not already there, OTRUNC - clear the existing stuff in the file
  if(redirect_type == 1 || redirect_type == 2){
    flags = O_WRONLY | O_CREAT | O_TRUNC;
  }else if(redirect_type == 3 || redirect_type == 4){
    flags = O_WRONLY | O_CREAT | O_APPEND;
    // no need for removing the existing stuff from the file
  }

  int file_descriptor = open(filename, flags, 0644);
  // 0644 - octal code for permissions, simply do 0777 if you don't give a fuck
  if(file_descriptor==-1){
    perror("open");
    return;
  }

  int fileno = (redirect_type == 1 || redirect_type == 3) ? STDOUT_FILENO : STDERR_FILENO;
  if(dup2(file_descriptor, fileno) == -1){
    perror("dup2");
    return;
  }
  close(file_descriptor); // it is of no use now, because it has been duplicated
}

void stop_redirect(int redirect_type) {
  if(redirect_type == 1 || redirect_type == 3){ // stdout
    if(saved_stdout!=-1){
      dup2(saved_stdout,STDOUT_FILENO);
      close(saved_stdout);
      saved_stdout = -1;
    }
  }else{ // stderr
    if(saved_stderr!=-1){
      dup2(saved_stderr, STDERR_FILENO);
      close(saved_stderr);
      saved_stderr = -1;
    }
  }
}


int job_index_id = 0;

void handle_job(std::span<std::string> cmds, int job_number, int& status){
  pid_t pid = fork();
  if(pid == 0){
    if(handle_cmds(cmds, false)) status=1;
    _exit(0);
  }else if(pid > 0){
    std::cout << "[" << job_number << "] " << pid << std::endl;
    size_t total_length = 0;
    for (const auto& x : cmds) {
      total_length += x.size() + 1;
    }
    std::string cmd_string;
    cmd_string.reserve(total_length);
    for(const auto &x:cmds) cmd_string.append(x).push_back(' ');
    
    jobs_map[job_index_id++] = {job_number, pid, std::move(cmd_string), job_status::Running};
  }else{
    perror("fork");
  }
  // no waiting here!
}


// Use of pipe to redirect the output of a file to this function
std::vector<std::string> execute_and_return_output(const std::string &file, std::span<char*> args){
  int pd[2];
  if(pipe(pd) == -1){
    perror("pipe"); return {};
  }
  pid_t id = fork();
  if(id == 0){
    // child process
    close(pd[0]);
    // no need to save the original std out bcs this process will die anyways
    dup2(pd[1], STDOUT_FILENO);
    close(pd[1]); // we can close bcs it has been copied already

    execv(file.c_str(),args.data());
    _exit(1); // child process dies
  }

  // parent process
  close(pd[1]);


  std::vector<std::string> possibles;
  possibles.reserve(32);
  std::string output;
  output.reserve(32);
  
  char buf[4096];
  ssize_t bytes_read; // signed size_t
  while((bytes_read = read(pd[0], buf, sizeof(buf))) > 0){
    for(size_t i=0;i<bytes_read;i++){
      if(buf[i]=='\n'){
        if(!output.empty()){
          possibles.push_back(std::move(output));
          output.clear();
          output.reserve(32);
        }
      }else{
        output.push_back(buf[i]);
      }
    }
  }

  close(pd[0]);
  waitpid(id, nullptr, 0);

  std::sort(possibles.begin(), possibles.end());
  possibles.erase(std::unique(possibles.begin(), possibles.end()), possibles.end());
  return possibles;
}

int handle_pipeline(std::span<std::string> left, std::span<std::string> right){
  int pd[2];
  if(pipe(pd) == -1){
    perror("pipe");
    return 1;
  }

  pid_t left_pid = fork();
  if(left_pid == -1){
    perror("fork");
    return 1;
  }else if(left_pid == 0){
    // left child
    close(pd[0]);
    // from now on write in pd[1]
    dup2(pd[1], STDOUT_FILENO);
    close(pd[1]); // already copied, so can close now

    int status = handle_cmds(left, false);
    _exit(status);
  }

  // if code is here, it's the parent process

  int right_pid = fork();
  if(right_pid == -1){
    perror("fork");
    return 1;
  }else if(right_pid == 0){
    close(pd[1]);
    dup2(pd[0], STDIN_FILENO);
    close(pd[0]);

    int status = handle_cmds(right, false);
    _exit(status);
  }

  close(pd[0]);
  close(pd[1]);
  waitpid(left_pid, nullptr, 0);
  
  // we care only about the pipeline's final output, so we need to check the exit status of the right pipeline
  int right_status;
  waitpid(right_pid, &right_status, 0);
  if(WIFEXITED(right_status)){
    // exited normally
    return WEXITSTATUS(right_status);
  } else {
    // exit the terminal ma boy
    return 1;
  }
  return 1;
}