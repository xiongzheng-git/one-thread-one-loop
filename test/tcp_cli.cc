#include"../source/server.hpp"

int main(){
    Socket cli;
    cli.CreateClient(8888,"127.0.0.1");
    std::string str="ni hao";
    for(int i=0;i<5;i++){
        sleep(1);
         cli.Send(str.c_str(),str.size());
        char buf[1024]={0};
        cli.Recv(buf,1023);
        DEBUG_LOG("%s",buf);
    }
    while(1) sleep(1);
    cli.Close();
    return 0;
}