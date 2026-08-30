CXX := g++
CXXFLAGS := -std=c++17 -Wall -Wextra -Wpedantic -pthread

.PHONY: all clean

all: client1 client2 client3

client1: client1.cpp client.h
	$(CXX) $(CXXFLAGS) client1.cpp -o $@

client2: client2.cpp client.h
	$(CXX) $(CXXFLAGS) client2.cpp -o $@

client3: client3.cpp client.h
	$(CXX) $(CXXFLAGS) client3.cpp -o $@

clean:
	rm -f client1 client2 client3 *.o
