#include "utils.hpp"
#include "builtin.hpp"
#include "executor.hpp"
#include "parser.hpp"

// The next 2 functions are for the auto completion - complete gemini, bcs I don't think this is even relevant
void enableRawMode(termios& orig_termios) {
    tcgetattr(STDIN_FILENO, &orig_termios);
    termios raw = orig_termios;
    // Disable canonical mode (line buffering) and local echo
    raw.c_lflag &= ~(ICANON | ECHO);
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
}

void disableRawMode(const termios& orig_termios) {
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &orig_termios);
}



std::string_view find_longest(std::span<const std::string> a, std::string_view b){
    if (a.empty()) return b;
    std::string_view first_match = a.front();
    size_t len = first_match.size();
    

    // remember that here a is sorted leicographically!! so we can compare the first and last element instead of all elements
    std::string_view last_match = a.back();
    size_t max_check = std::min(len, last_match.size());
    size_t i = b.size();
    while(i < max_check && first_match[i] == last_match[i]) i++;
    return first_match.substr(0,i);
}

std::string_view get_ending(std::string_view a){
  const size_t pos = a.rfind(' ');
  if(pos == std::string_view::npos) return a;
  return a.substr(pos+1);
}

std::optional<std::string> get_last(std::string_view a){
	if(a.empty() || a.back() != ' ') return std::nullopt;
	auto cmds = parse(a);
	if(cmds.size()==2) return cmds[0];
	return std::nullopt;
}

void handle_auto_complete(std::string &a){
    char c;
    std::vector<std::string> possibles;
    bool single_tab = false;

    std::string current_cmd;
    size_t history_index = history_cmds.size(); 

    while (read(STDIN_FILENO, &c, 1) == 1) {
      if (c == '\n') {
        single_tab = false;
        std::cout << "\n";
        break;
      }else if (c == '\t') {
        if(single_tab){
          std::cout << std::endl;
          for(auto x:possibles) std::cout << x << "  ";
          std::cout << "\n$ " << a;
          single_tab = false;
          continue;
        }

		    auto cmds = parse(a);
		
        // to handle the "complete builtin"
        if(!cmds.empty() && complete_map.find(cmds[0])!=complete_map.end()){
          execute_complete_statement(cmds, a, single_tab, possibles);
        }else{
          std::string_view end = get_ending(a);
          possibles = get_all_possibles(end);
          if(possibles.empty()){
            std::cout << '\x07'; // bell character
          }else if(possibles.size() == 1){
            std::string_view remainder = std::string_view(possibles[0]).substr(end.length());
            std::cout << remainder;
            a.append(remainder);
          }else{
            std::string_view remainder = find_longest(possibles,end).substr(end.length());
            std::cout << remainder;
            a.append(remainder);
            std::cout << '\x07';
            single_tab = true;
          }
        }
      }else if (c == 127) { // Backspace handling
        single_tab = false;
        if(!a.empty()) {
            a.pop_back();
            std::cout << "\b \b";
        }
      }else if(c == '\x1b'){
        char seq[2];
        if (read(STDIN_FILENO, &seq[0], 1) == 1 && read(STDIN_FILENO, &seq[1], 1) == 1) {
          if (seq[0] == '[') {
            if(seq[1] == 'A') { // UP ARROW PRESSED
              if(history_index == history_cmds.size()){
                current_cmd = a;
              }
              if(history_index>0){
                history_index--;
                a = history_cmds[history_index];
                std::cout << "\x1b[2K\r$ " << a;
              }
            }else if (seq[1] == 'B') { // DOWN ARROW PRESSED
              if(history_index < history_cmds.size()){
                history_index++;
                if(history_index == history_cmds.size()){
                  a = current_cmd;
                }else{
                  a = history_cmds[history_index];
                }
                std::cout << "\x1b[2K\r$ " << a;
              }
            }
          }
        }
      }else{ // Normal character
        single_tab = false;
        a.push_back(c);
        std::cout << c;
      }
    }
}

std::vector<std::span<std::string>> split_commands(std::span<std::string> cmds){
    std::vector<std::span<std::string>> cmd_list;
    size_t start = 0;
    for(size_t i=0;i<cmds.size();i++){
      if(cmds[i] == "&"){
        if(i>start) cmd_list.emplace_back(cmds.data()+start, i-start);
        start = i+1;
      }
    }
    if(cmds.size()>start){
      cmd_list.emplace_back(cmds.data()+start,cmds.size()-start);
    }
    if(cmds.back() == "&") cmd_list.push_back({});
    return cmd_list;
}

int handle_cmds(std::span<std::string> cmds, bool make_fork = true){
  int redirect_type = 0; // 1 = stdout, 2 = stderr        
  if(cmds.empty()) return 0;

    // take care of the pipe "|" operator here recursilvely from right to left
    for(int i=cmds.size()-1;i>=0;i--){
      if(cmds[i] == "|"){
        return handle_pipeline(cmds.first(i), cmds.subspan(i+1));
      }
    }

    
    std::vector<std::string> allowed_redirections = {"1>", ">", "1>>", ">>", "2>", "2>>"};
    if(cmds.size()>2 && contains(allowed_redirections, cmds[cmds.size()-2])){
      handle_redirections(cmds, redirect_type);
    }

    if(cmds[0] == "exit"){
      if(redirect_type) stop_redirect(redirect_type);
      return 1;
    }else if(is_builtin(cmds[0])){
      handle_builtin(cmds);
    }else{
      std::optional<fs::directory_entry> obj = check_for_executable_in_path(cmds[0]);
      if(obj.has_value()){
        execute(obj.value(),cmds,make_fork);
      }else{
        std::cerr << cmds[0] << ": command not found" << std::endl;
      }
    }
    if(redirect_type){
      stop_redirect(redirect_type);
      redirect_type = 0;
    }
    return 0;
}

void execute_complete_statement(std::vector<std::string> &cmds, std::string &a, bool &single_tab, std::vector<std::string>& possibles){
	auto it = complete_map.find(cmds[0]);
  if(it==complete_map.end()) return;
  std::error_code ec;

  if(!fs::is_regular_file(it->second, ec)) return;

  static char empty_str[] = "";
	std::array<char*,5> args;
	args[0] = const_cast<char*>(complete_map[cmds[0]].c_str());
	args[1] = cmds[0].data();

	if(a.back() == ' '){
		args[2] = empty_str;
		args[3] = (cmds.size()>=1) ? cmds.back().data() : empty_str;
	}else{
		args[2] = const_cast<char*>(cmds[cmds.size()-1].c_str());
		args[3] = (cmds.size()>=2) ? cmds[cmds.size()-2].data() : empty_str;
	}
	args[4] = nullptr;
	setenv("COMP_LINE", a.c_str(), 1);
  // std::to_string is inefficient, rather std::to_chars is way more optimal
	// setenv("COMP_POINT", std::to_string(a.size()).c_str(), 1);

  char point_buf[32];
  auto [ptr, _] = std::to_chars(point_buf, point_buf + sizeof(point_buf) - 1, a.size()); // converts a.size() to string and stores it in buf
  *ptr = '\0'; // sets the ending of the output to \0 to mark the end
  setenv("COMP_POINT", point_buf, 1);

	possibles = execute_and_return_output(it->second, args);
	
	// std::cout << "Size is " << possibles.size() << " -> "; for(auto x:possibles) std::cout << x << " "; std::cout << std::endl;

	single_tab = false;
	if(possibles.empty()){
		std::cout << '\x07';
		return;
	}else if(possibles.size()==1){
		std::string_view rem = possibles[0];
    if(a.back()!=' ') rem = rem.substr(cmds.back().size());
		a.append(rem).push_back(' ');
		std::cout << rem << " ";
	}else{
		std::string_view end = (!a.empty() && a.back() == ' ') ? std::string_view("") : std::string_view(cmds.back());
    std::string_view remainder = find_longest(possibles, end).substr(end.length());
    std::cout << remainder;
		a.append(remainder);
		std::cout << '\x07';
		single_tab = true;
	}
}