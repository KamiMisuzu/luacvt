local t = os.time({year = 2024, month = 4, day = 24, hour = 6, min = 0, sec = 0})
print(os.date("%Y-%m-%d %H", t))
print(os.date("*t", t).year)
