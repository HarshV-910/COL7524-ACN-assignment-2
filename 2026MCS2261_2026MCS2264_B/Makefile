CXX = g++
CXXFLAGS = -std=c++17 -pthread -Wall -Wextra

all: load_balancer

load_balancer: load_balancer.cpp
	$(CXX) $(CXXFLAGS) load_balancer.cpp -o load_balancer

clean:
	rm -f load_balancer