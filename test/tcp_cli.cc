#include"../source/server.hpp"

int main(){
    Socket cli;
    cli.CreateClient(8888,"127.0.0.1");
    std::string str="ni hao";
    cli.Send(str.c_str(),str.size());
    char buf[1024]={0};
    cli.Recv(buf,1023);
    DEBUG_LOG("%s",buf);
    cli.Close();
    return 0;
}