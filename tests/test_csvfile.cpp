#include "doctest/doctest.h"
#include "csvfile.h"

#include <fstream>
#include <string>

TEST_CASE("CSVFile: cells in any order")
{
    // both line endings, and an empty row
    for (const char* end : { "\r\n", "\n" }) {
        {
            std::ofstream out("cells.csv", std::ios::binary);
            for (int row = 1; row <= 40; ++row) {
                if (row != 7)
                    for (int col = 1; col <= 12; ++col)
                        out << row * 100 + col << ","; // without a comma after it, the last one is not read
                out << end;
            }
        }
        CSVFile file;
        REQUIRE(file.open("cells.csv") == NO_ERR);
        for (int i = 0; i < 2000; ++i) {
            const int row = 1 + (i * 17) % 39, col = 1 + (i * 7) % 12;
            long value = -1;
            file.readLong(row, col, value);
            CHECK(value == (row == 7 ? 0 : row * 100 + col));
        }
        // outside of the table
        long value = -1;
        file.readLong(1000, 1, value);
        CHECK(value == 0);
        file.readLong(0, 1, value);
        CHECK(value == 0);
        file.close();

        // another file in the same object
        {
            std::ofstream out("cells2.csv", std::ios::binary);
            out << "1,2," << end << "x,y," << end << "30,40," << end << "5,6," << end;
        }
        REQUIRE(file.open("cells2.csv") == NO_ERR);
        file.readLong(3, 2, value);
        CHECK(value == 40);
        file.close();
    }
}
