#include "builtin.hpp"
#include "executor.hpp"

std::vector<std::string> builtins = {"exit", "type", "echo", "pwd", "cd", "jobs", "complete", "history", "declare"};
std::unordered_map<std::string, std::string> complete_map;
std::map<int, job_record> jobs_map;
std::set<int> free_job_nos;
std::set<int> occupied_job_nos;

bool is_builtin(std::string_view a) {
    for(auto const &b:builtins){
        if(a == b) return true;
    }
    return false;
}

void handle_type(std::span<std::string> cmds){
    if(cmds.size() == 1){
        std::cout << std::endl;
        return;
    }
    for(size_t i=1;i<cmds.size();i++){
        if(is_builtin(cmds[i])){
            std::cout << cmds[i] << " is a shell builtin" << std::endl;
        }else{
            std::optional<fs::directory_entry> obj = check_for_executable_in_path(cmds[i]);
            if(obj.has_value()){
                std::cout << cmds[i] << " is " << obj.value().path().string() << std::endl;
            }else{
                std::cerr << cmds[i] <<": not found" << std::endl;
            }
        }
    }
}

void handle_echo(std::span<std::string> cmds){
    for(size_t i=1;i<cmds.size();i++){
        if(i!=cmds.size()-1) std::cout << cmds[i] << " ";
        else std::cout << cmds[i];
    }
    std::cout << std::endl;
}

void handle_pwd(std::span<std::string> cmds){
    if(cmds.size() == 1){
        // this is actually not optimal bcs it creates rhe std::fs::path object and then does heap allocations
        // std::cout << fs::current_path().string() << std::endl;
        char buf[4096];
        if(getcwd(buf, sizeof(buf))!=nullptr){
            std::cout << buf << "\n";
        }
    }else{
        std::cerr << "pwd: expected 0 arguments; got " << cmds.size()-1 << std::endl;
    }
}

void handle_cd(std::span<std::string> cmds){
    if(cmds.size() > 2){
        std::cerr << "Too many args for cd command" << std::endl;
        return;
    }else if(cmds.size() == 1){
        if(chdir(std::getenv("HOME"))!=0){
            perror("HOME");
            return;
        }
    }else{
        if(cmds[1][0] == '~'){
            std::string expanded_address;
            expanded_address.reserve(64);
            expanded_address.append(std::getenv("HOME")).append(cmds[1], 1, std::string::npos);
            cmds[1] = std::move(expanded_address);
        }
        if(chdir(cmds[1].c_str()) != 0){
            std::cerr << cmds[1] << ": No such file or directory" << std::endl;
        }
    }
}


void handle_complete(std::span<std::string> cmds){
    if(cmds.size() == 3){
        if(cmds[1]=="-p"){
            auto it = complete_map.find(cmds[2]);
            if(it!=complete_map.end()){
                std::cout << "complete -C \'" << it->second << "\' " <<  cmds[2] << std::endl;
            }else{
                std::cout << "complete: "<< cmds[2]<<": no completion specification" <<std::endl;
            }
        }else if(cmds[1] == "-r"){
            complete_map.erase(cmds[2]);
        }
    }else if(cmds.size() == 4 && cmds[1] == "-C"){
        complete_map[cmds[3]] = cmds[2];
    }
}

int last = -1, second_last = -1;

void find_last_and_second_last(){
    if(jobs_map.size()>=1){
        auto it = jobs_map.end();
        it--;
        last = it->first;
        if(jobs_map.size()>=2){
            it--;
            second_last = it->first;
        }else{
            second_last = -1;
        }
    }else{
        last = -1;
        second_last = -1;
    }
}

void print_job(const job_record& jb){
  std::cout << "[" << jb.job_number << "]";
  find_last_and_second_last();
  if(jobs_map[last].job_number == jb.job_number) std::cout << "+  ";
  else if(jobs_map[second_last].job_number == jb.job_number) std::cout << "-  ";
  else std::cout << "   ";
  if(jb.js == job_status::Running) std::cout << std::left << std::setw(24) << "Running";
  else std::cout << std::left << std::setw(24) << "Done";
  std::cout << jb.command_string << "\n";
}

void update_background_jobs(){
  for(auto it = jobs_map.begin();it!=jobs_map.end();){
    if(it->second.js == job_status::Running){
      int status;
      // to check if it's still active or not
      pid_t result = waitpid(it->second.process_id, &status, WNOHANG);
      if(result > 0){
        it->second.js = job_status::Done;
        print_job(it->second);
        // removing the job
        occupied_job_nos.erase(it->second.job_number);
        free_job_nos.insert(it->second.job_number);    
        it = jobs_map.erase(it);
        continue;
      }
      it++;
    }
  }
}

void update_job_states() {
    for (auto& [id, job] : jobs_map) {
        if (job.js == job_status::Running) {
            int status;
            pid_t result = waitpid(job.process_id, &status, WNOHANG);
            if (result > 0) {
                job.js = job_status::Done;
            }
        }
    }
}

void handle_jobs(std::span<std::string> cmds){
    update_job_states();
    
    for(const auto& x:jobs_map) print_job(x.second);
    
    for (auto it = jobs_map.begin(); it != jobs_map.end(); ) {
        if (it->second.js == job_status::Done){
            // removing the jobhistory
            occupied_job_nos.erase(it->second.job_number);
            free_job_nos.insert(it->second.job_number);
            it = jobs_map.erase(it);
        } else {
            it++;
        }
    }
}

std::vector<std::string> history_cmds;

void load_history(const char* filename){
    if(filename == nullptr){
        return;
    }

    int fd = open(filename, O_RDONLY | O_CREAT, 0777);
    if(fd == -1){
        perror("open");
        return;
    }
    char buf[4096];
    ssize_t bytes_read;
    std::string data;
    data.reserve(32);

    while((bytes_read = read(fd, &buf, sizeof(buf))) > 0){
        const char* start = buf;
        const char* end = buf + bytes_read;
        for(const char* p = start; p<end;p++){
            if(*p == '\n'){
                data.append(start, p-start);
                if(!data.empty()){
                    history_cmds.push_back(std::move(data));
                    data.clear();
                    data.reserve(32);
                }
                start = p+1;
            }
        }
        data.append(start, end - start);
    }
    if(!data.empty()){
        history_cmds.push_back(std::move(data));
    }
    close(fd);
}

void write_history(const char* filename ,bool append){
    if(filename == nullptr){
        return;
    }
    int flags = O_WRONLY | O_CREAT | O_TRUNC;
    if(append) flags = O_WRONLY | O_CREAT | O_APPEND;
    int fd = open(filename, flags , 0644);
    if(fd == -1){
        perror("open");
        return;
    }
    size_t total_size = 0;
    for(const auto&x:history_cmds) total_size += x.size()+1;
    std::string buf;
    buf.reserve(total_size);
    for(const auto&x:history_cmds){
        buf.append(x).push_back('\n');
    }

    if(write(fd, buf.data(),buf.size()) == -1){
        perror("write");
        return;
    }
    close(fd);
    history_cmds.clear();
}

void handle_history(std::span<std::string> cmds){
    size_t i=0;
    
    if(cmds.size() >= 3 && cmds[1] == "-r"){
        load_history(cmds[2].data());
        return;
    }else if(cmds.size()>=3 && (cmds[1] == "-w" || cmds[1] == "-a")){
        write_history(cmds[2].data(), (cmds[1] == "-a"));
        return;
    }else if(cmds.size()>=2){
        int value = 0;
        auto [ptr, ec] = std::from_chars(cmds[1].data(), cmds[1].data()+cmds[1].size(), value);
        if(ec == std::errc{}){
            if(value>=0 && value<=history_cmds.size()){
                i = history_cmds.size()-value;
            }
        }
    }
    for(;i<history_cmds.size();i++){
        std::cout << "\t" << i+1 << " " << history_cmds[i] << std::endl;
    }
}

std::unordered_map<std::string, std::string> variables;

bool is_valid(const std::string &a){
    if(a.empty()) return false;
    if(!(a[0] == '_' || (a[0] <= 'z' && a[0] >='a') || (a[0] <= 'Z' && a[0] >= 'A'))) return false;
    for(size_t i=1;i<a.size();i++){
        if(!(a[i] == '_' || (a[i] <= 'z' && a[i] >='a') || (a[i] <= 'Z' && a[i] >= 'A') || (a[i] >= '0' && a[i] <= '9'))) return false;
    }
    return true;
}

void handle_declare(std::span<std::string> cmds){
    if(cmds.size() == 3 && cmds[1] == "-p"){
        auto it = variables.find(cmds[2]);
        if(it!=variables.end()){
            std::cout << "declare -- " << it->first << "=\"" << it->second << "\"\n";
        }else{
            std::cout << "declare: " << cmds[2] << ": not found\n";
        }
    }else if(cmds.size()==2){
        std::string_view cmd_view = cmds[1];
        size_t pos = cmds[1].find('=');
        if(pos != std::string_view::npos){
            std::string key(cmd_view.substr(0, pos));
            if(!is_valid(key)){
                std::cout << "declare: `" << cmds[1] << "\': not a valid identifier\n";
                return;
            }
            std::string val(cmd_view.substr(pos + 1));
            variables.insert_or_assign(std::move(key),std::move(val));
        }else{
            std::cout << "declare: `" << cmds[1] << "\': not a valid identifier\n";
        }
    }else{
        std::cout << "declare: `" << cmds[1] << "\': not a valid identifier\n";
    }
}

void handle_builtin(std::span<std::string> cmds){
    if(cmds[0] == "type"){
        handle_type(cmds);
        }else if(cmds[0] == "echo"){
        handle_echo(cmds);
    }else if(cmds[0] == "pwd"){
        handle_pwd(cmds);
    }else if(cmds[0] == "cd"){
        handle_cd(cmds);
    }else if(cmds[0] == "jobs"){
        handle_jobs(cmds);
    }else if(cmds[0] == "complete"){
        handle_complete(cmds);
    }else if(cmds[0] == "history"){
        handle_history(cmds);
    }else if(cmds[0] == "declare"){
        handle_declare(cmds);
    }
}

void handle_redirections(std::span<std::string>& cmds, int& redirect_type){
    std::string_view op = cmds[cmds.size()-2];
    if(op == "1>" || op == ">"){
        redirect_type = 1;
    }else if(op == "2>"){
        redirect_type = 2;
    }else if(op == "1>>" || op == ">>"){
        redirect_type = 3;
    }else{ // 2>>
        redirect_type = 4;
    }
    start_redirect(cmds[cmds.size()-1].c_str(),redirect_type);
    // the underlying vector is not decremented
    cmds = cmds.first(cmds.size()-2);
}