RAYLIB_SRC = /root/Downloads/Zips/GameEngines/SproutVale/tools/SvAnimator-New/raylib
RAYLIB_LIB = $(RAYLIB_SRC)/build/raylib/libraylib.a
RAYLIB_INC = $(RAYLIB_SRC)/src

CXX      = g++
CXXFLAGS = -std=c++17 -O2 -Wall -I$(RAYLIB_INC)
LDFLAGS  = $(RAYLIB_LIB) -lGL -lm -lpthread -ldl -lrt -lX11

TARGET = svanimator

$(TARGET): main.cpp
	$(CXX) $(CXXFLAGS) main.cpp -o $(TARGET) $(LDFLAGS)

clean:
	rm -f $(TARGET)