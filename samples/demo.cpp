// NightCode prototype: theme + lexer + autocomplete demo
#include <string>
#include <vector>

namespace demo {

struct Point {
    int x = 0;
    int y = 0;
};

// Adds two points; returns a new value.
Point add(const Point& a, const Point& b) {
    Point result;
    result.x = a.x + b.x;
    result.y = a.y + b.y;
    return result;
}

int main() {
    std::vector<Point> points{{1, 2}, {3, 4}};
    Point sum = add(points[0], points[1]);
    const char* label = "sum";
    return sum.x + sum.y;
}

}  // namespace demo
