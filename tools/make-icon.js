// Writes the app icon in Haiku's vector format (HVIF) as a resource file:
//
//   node tools/make-icon.js > app/Icon.rdef
//
// The drawing follows the artwork of Spyhop for Windows, Linux and macOS (tools/app-icon-source.png in that repository), in
// the coordinates of that picture (1254 x 1254). Haiku has no command-line tool for this format; its own editor is
// Icon-O-Matic. The format is described by Haiku's source, src/libs/icon/flat_icon.

const kPictureSize = 1254;
const kIconSize = 64;
const scale = kIconSize / kPictureSize;

// ---- The drawing ----

// Each style is a colour, or a gradient from the top (y1) to the bottom (y2)
const styles = {
	tile: { y1: 60, y2: 1190, stops: [[0, "#38b0ff"], [90, "#1478e6"], [255, "#04307e"]] },
	drumTop: { y1: 490, y2: 615, stops: [[0, "#3f9bff"], [255, "#8fdcff"]] },
	drum: { y1: 560, y2: 1040, stops: [[0, "#2e8fff"], [255, "#1a74f0"]] },
	rim: "#6ccdff",
	gap: "#063a94",
	body: { y1: 130, y2: 1090, stops: [[0, "#1b2740"], [120, "#0a1020"], [255, "#121b2e"]] },
	fin: { y1: 410, y2: 665, stops: [[0, "#33415a"], [255, "#0d1422"]] },
	white: { y1: 280, y2: 860, stops: [[0, "#ffffff"], [255, "#dbe6ff"]] },
	eye: "#4c79b8"
};

// From the back to the front
const shapes = [
	["tile", "M58 330 C58 130 130 54 330 54 L924 54 C1124 54 1196 130 1196 330 L1196 914 C1196 1114 1124 1190 924 1190 "
		+ "L330 1190 C130 1190 58 1114 58 914 Z"],

	// The database: a drum with two gaps
	["drum", "M474 550 C474 516 594 488 742 488 C890 488 1010 516 1010 550 L1010 970 C1010 1010 890 1042 742 1042 "
		+ "C594 1042 474 1010 474 970 Z"],
	["drumTop", "M474 550 C474 516 594 488 742 488 C890 488 1010 516 1010 550 C1010 585 890 614 742 614 "
		+ "C594 614 474 585 474 550 Z"],
	["gap", "M474 676 C474 720 594 748 742 748 C890 748 1010 720 1010 676 L1010 704 C1010 744 890 770 742 770 "
		+ "C594 770 474 744 474 704 Z"],
	["rim", "M474 704 C474 744 594 770 742 770 C890 770 1010 744 1010 704 L1010 690 C1010 728 890 756 742 756 "
		+ "C594 756 474 728 474 690 Z"],
	["gap", "M474 820 C474 864 594 892 742 892 C890 892 1010 864 1010 820 L1010 848 C1010 888 890 914 742 914 "
		+ "C594 914 474 888 474 848 Z"],
	["rim", "M474 848 C474 888 594 914 742 914 C890 914 1010 888 1010 848 L1010 834 C1010 872 890 900 742 900 "
		+ "C594 900 474 872 474 834 Z"],

	// The orca: back fin, body with tail, and the white parts
	["body", "M374 142 C386 122 420 128 450 136 C510 152 550 184 584 216 L390 312 C418 268 424 210 374 142 Z"],
	["body", "M1050 356 C1020 290 900 200 740 200 C540 200 360 300 270 460 C200 590 210 760 290 860 C340 920 380 930 394 976 "
		+ "C410 1040 460 1086 518 1094 C488 1040 494 1000 624 990 C590 920 520 880 430 874 C370 820 360 740 410 660 "
		+ "C440 616 560 560 680 510 C840 470 990 440 1050 356 Z"],
	["white", "M1040 374 C980 384 900 380 850 372 C770 366 710 430 676 510 C820 480 990 450 1040 374 Z"],
	["white", "M668 324 C664 290 720 276 768 278 C820 280 852 298 850 310 C840 336 780 352 740 350 C700 348 670 340 668 324 Z"],
	["white", "M284 700 C250 640 270 480 400 478 C460 480 440 540 456 566 C420 620 360 680 376 760 C382 800 400 840 420 862 "
		+ "C370 830 350 780 346 720 C346 690 366 620 340 620 C310 620 300 660 284 700 Z"],
	["fin", "M700 406 C600 408 500 480 440 610 C426 640 430 668 470 666 C560 650 640 580 668 510 C680 470 690 440 700 406 Z"],
	["eye", "M848 342 C848 318 884 318 884 342 C884 366 848 366 848 342 Z"]
];

// ---- The format ----

const bytes = [];
const add = (...values) => bytes.push(...values);
const colour = (text) => [1, 3, 5].map((at) => parseInt(text.substr(at, 2), 16));

// One byte for whole numbers from -32 to 95, two bytes for everything else
function addCoordinate(value) {
	if (Math.abs(value - Math.round(value)) < 0.005 && value >= -32 && value <= 95) {
		add(Math.round(value) + 32);
		return;
	}
	const number = Math.round((value + 128) * 102) | 0x8000;
	add(number >> 8, number & 0xff);
}

// 1 bit sign, 6 bits exponent, 17 bits fraction
function addFloat(value) {
	if (value === 0) {
		add(0, 0, 0);
		return;
	}
	const size = Math.abs(value);
	const exponent = Math.floor(Math.log2(size));
	const fraction = Math.floor((size / 2 ** exponent - 1) * 2 ** 17);
	const number = ((value < 0 ? 1 : 0) << 23) | ((exponent + 32) << 17) | fraction;
	add((number >> 16) & 0xff, (number >> 8) & 0xff, number & 0xff);
}

add(0x6e, 0x63, 0x69, 0x66);

// Styles
const styleNames = Object.keys(styles);
add(styleNames.length);
for (const name of styleNames) {
	const style = styles[name];
	if (typeof style === "string") {
		add(3, ...colour(style));
		continue;
	}

	// A linear gradient runs from x = -64 to x = 64; the matrix turns it and puts it in its place
	const half = (style.y2 - style.y1) * scale / 128;
	add(2, 0, 0x02 | 0x04, style.stops.length);
	[0, half, -half, 0, kIconSize / 2, (style.y1 + style.y2) * scale / 2].forEach(addFloat);
	for (const [offset, text] of style.stops)
		add(offset, ...colour(text));
}

// Paths: closed curves, each point with the control points before and after it
add(shapes.length);
for (const [, path] of shapes) {
	const points = [];
	for (const [, command, text] of path.matchAll(/([MLC])([^MLCZ]*)/g)) {
		const numbers = text.trim().split(/[ ,]+/).map((number) => Number(number) * scale);
		const last = points[points.length - 1];
		const [x, y] = numbers.slice(-2);
		if (command === "C") {
			last.out = [numbers[0], numbers[1]];
			points.push({ at: [x, y], in: [numbers[2], numbers[3]], out: [x, y] });
		} else {
			points.push({ at: [x, y], in: [x, y], out: [x, y] });
		}
	}

	// The last point is the first one again
	const last = points[points.length - 1];
	if (Math.hypot(last.at[0] - points[0].at[0], last.at[1] - points[0].at[1]) < 0.01) {
		points[0].in = last.in;
		points.pop();
	}
	add(0x02, points.length);
	for (const point of points)
		[...point.at, ...point.in, ...point.out].forEach(addCoordinate);
}

// Shapes: one path each
add(shapes.length);
shapes.forEach(([style], index) => add(10, styleNames.indexOf(style), 1, index, 0));

// ---- The resource file ----

const hex = bytes.map((byte) => byte.toString(16).toUpperCase().padStart(2, "0")).join("");
console.log("// Made by tools/make-icon.js. Do not edit.\n");
console.log("resource vector_icon array {");
for (const line of hex.match(/.{1,72}/g))
	console.log(`\t$"${line}"`);
console.log("};");
