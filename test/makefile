all: server client
server:tcp_srv.cc
	g++ -std=c++11 $^ -o  $@ -g
client:tcp_cli.cc
	g++ -std=c++11 $^ -o $@
.PHONY:clean
clean:
	rm -rf server client