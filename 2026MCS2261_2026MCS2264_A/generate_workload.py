from pathlib import Path
import random
import string

random.seed(42)

BASE = Path("workload")

def normal_line():
    length = random.randint(60, 80)
    return ''.join(
        random.choices(
            string.ascii_letters + string.digits + ' ',
            k=length
        )
    ) + '\n'

def long_line():
    # > Q (Q = 8192 bytes)
    return ''.join(
        random.choices(
            string.ascii_letters + string.digits + ' ',
            k=9000
        )
    ) + '\n'

def create_file(path, target_size, add_long=False):
    lines = []

    if add_long:
        lines.append(long_line())

    current_size = sum(len(x.encode()) for x in lines)

    # Add only complete normal lines.
    while True:
        line = normal_line()
        line_size = len(line.encode())

        if current_size + line_size > target_size:
            break

        lines.append(line)
        current_size += line_size

    # File can be slightly below the nominal target,
    # but every normal line remains 60–80 bytes.
    with open(path, 'w') as f:
        f.writelines(lines)

sizes = {
    "small": 1024,
    "medium": 30 * 1024,
    "large": 150 * 1024
}

for category, size in sizes.items():
    for i in range(1, 4):
        path = BASE / category / f"{category}{i}.txt"

        add_long = (
            category == "large" and i == 1
        )

        create_file(path, size, add_long)

print("Workload generated successfully.")