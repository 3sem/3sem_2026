# Небольшой генератор SVG-графиков для отчётов.
#
#   awk -v kind=bars  -v out=file.svg -v title="..." -v xlabel="..." \
#       -v ylabel="..." -f plot.awk data.csv
#
# CSV: первая строка - названия серий (первый столбец игнорируется),
# дальше по строке: подпись, значения серий через запятую.

function esc(s) {
    gsub(/&/, "\\&amp;", s)
    gsub(/</, "\\&lt;", s)
    gsub(/>/, "\\&gt;", s)
    return s
}

BEGIN {
    FS = ","
    if (width == "")  width = 900
    if (height == "") height = 560
    left = 70; right = 170; top = 50; bottom = 80
    color[0] = "#4e79a7"; color[1] = "#f28e2b"; color[2] = "#e15759"
    color[3] = "#76b7b2"; color[4] = "#59a14f"; color[5] = "#edc949"
}

NR == 1 {
    for (i = 2; i <= NF; ++i)
        series[i - 1] = $i
    count = NF - 1
    next
}

{
    ++rows
    label[rows] = $1
    for (i = 2; i <= NF; ++i) {
        value[rows, i - 1] = $i + 0
        if (value[rows, i - 1] > maximum)
            maximum = value[rows, i - 1]
    }
}

END {
    if (rows == 0) {
        print "plot.awk: no data" > "/dev/stderr"
        exit 1
    }
    if (maximum <= 0)
        maximum = 1

    scale = 1
    while (maximum / scale >= 10) scale *= 10
    while (maximum / scale < 1)  scale /= 10
    n = maximum / scale
    if (n <= 1)       top_value = scale
    else if (n <= 2)  top_value = 2 * scale
    else if (n <= 5)  top_value = 5 * scale
    else              top_value = 10 * scale

    plot_w = width - left - right
    plot_h = height - top - bottom
    bottom_y = height - bottom

    print "<?xml version=\"1.0\" encoding=\"UTF-8\"?>" > out
    printf "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%d\" height=\"%d\">\n", width, height > out
    printf "<rect width=\"%d\" height=\"%d\" fill=\"white\"/>\n", width, height > out
    printf "<text x=\"%d\" y=\"30\" text-anchor=\"middle\" font-size=\"18\" font-family=\"sans-serif\">%s</text>\n", width / 2, esc(title) > out

    for (t = 0; t <= 5; ++t) {
        y = bottom_y - plot_h * t / 5
        printf "<line x1=\"%d\" y1=\"%.1f\" x2=\"%d\" y2=\"%.1f\" stroke=\"#dddddd\"/>\n", left, y, width - right, y > out
        printf "<text x=\"%d\" y=\"%.1f\" text-anchor=\"end\" font-size=\"11\" font-family=\"sans-serif\">%.4g</text>\n", left - 8, y + 4, top_value * t / 5 > out
    }

    printf "<line x1=\"%d\" y1=\"%d\" x2=\"%d\" y2=\"%d\" stroke=\"black\"/>\n", left, top, left, bottom_y > out
    printf "<line x1=\"%d\" y1=\"%d\" x2=\"%d\" y2=\"%d\" stroke=\"black\"/>\n", left, bottom_y, width - right, bottom_y > out

    printf "<text x=\"%d\" y=\"%d\" text-anchor=\"middle\" font-size=\"13\" font-family=\"sans-serif\">%s</text>\n", left + plot_w / 2, height - 40, esc(xlabel) > out
    printf "<text x=\"20\" y=\"%d\" text-anchor=\"middle\" font-size=\"13\" font-family=\"sans-serif\" transform=\"rotate(-90 20 %d)\">%s</text>\n", top + plot_h / 2, top + plot_h / 2, esc(ylabel) > out

    if (kind == "bars") {
        group = plot_w / rows
        bar_w = group * 0.65 / count
        for (r = 1; r <= rows; ++r) {
            center = left + group * (r - 0.5)
            for (s = 1; s <= count; ++s) {
                h = plot_h * value[r, s] / top_value
                x = center - group * 0.325 + bar_w * (s - 1)
                printf "<rect x=\"%.1f\" y=\"%.1f\" width=\"%.1f\" height=\"%.1f\" fill=\"%s\"/>\n", x, bottom_y - h, bar_w - 1, h, color[(s - 1) % 6] > out
                if (rows * count <= 15)
                    printf "<text x=\"%.1f\" y=\"%.1f\" text-anchor=\"middle\" font-size=\"10\" font-family=\"sans-serif\">%.4g</text>\n", x + bar_w / 2, bottom_y - h - 4, value[r, s] > out
            }
            printf "<text x=\"%.1f\" y=\"%d\" text-anchor=\"middle\" font-size=\"12\" font-family=\"sans-serif\">%s</text>\n", center, bottom_y + 18, esc(label[r]) > out
        }
    } else {
        step = (rows <= 14) ? 1 : int((rows + 13) / 14)
        for (r = 1; r <= rows; ++r) {
            x = (rows == 1) ? left + plot_w / 2 : left + plot_w * (r - 1) / (rows - 1)
            if ((r - 1) % step == 0 || r == rows)
                printf "<text x=\"%.1f\" y=\"%d\" text-anchor=\"middle\" font-size=\"11\" font-family=\"sans-serif\">%s</text>\n", x, bottom_y + 18, esc(label[r]) > out
        }
        for (s = 1; s <= count; ++s) {
            printf "<polyline fill=\"none\" stroke=\"%s\" stroke-width=\"2\" points=\"", color[(s - 1) % 6] > out
            for (r = 1; r <= rows; ++r) {
                x = (rows == 1) ? left + plot_w / 2 : left + plot_w * (r - 1) / (rows - 1)
                y = bottom_y - plot_h * value[r, s] / top_value
                printf "%.1f,%.1f ", x, y > out
            }
            print "\"/>" > out
            for (r = 1; r <= rows; ++r) {
                x = (rows == 1) ? left + plot_w / 2 : left + plot_w * (r - 1) / (rows - 1)
                y = bottom_y - plot_h * value[r, s] / top_value
                printf "<circle cx=\"%.1f\" cy=\"%.1f\" r=\"3\" fill=\"%s\"/>\n", x, y, color[(s - 1) % 6] > out
            }
        }
    }

    if (count > 1) {
        for (s = 1; s <= count; ++s) {
            y = top + 15 + (s - 1) * 22
            printf "<rect x=\"%d\" y=\"%.1f\" width=\"12\" height=\"12\" fill=\"%s\"/>\n", width - right + 15, y, color[(s - 1) % 6] > out
            printf "<text x=\"%d\" y=\"%.1f\" font-size=\"12\" font-family=\"sans-serif\">%s</text>\n", width - right + 33, y + 11, esc(series[s]) > out
        }
    }

    print "</svg>" > out
}
