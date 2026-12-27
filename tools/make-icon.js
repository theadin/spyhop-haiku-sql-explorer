// Writes the app icon in Haiku's vector format (HVIF) as a resource file:
//
//   node tools/make-icon.js > app/Icon.rdef
//   node tools/make-icon.js --hvif FILE.hvif     (only the icon itself, to look at it: Haiku's "translate" makes a PNG of it)
//
// The orca and the database follow the artwork of Spyhop for Windows, Linux and macOS (tools/app-icon-source.png in that
// repository), but drawn the way Haiku's own icons are: objects that stand on the desktop without a tile behind them, seen a
// little from above, with the light from the upper left, a black outline of 2 units and a see-through shadow to the right.
//
// Haiku has no command-line tool for this format; its own editor is Icon-O-Matic. The format is described by Haiku's source,
// src/libs/icon/flat_icon. The picture is 64 x 64 units.

const fs = require("fs");

// The orca is in the coordinates of the artwork (1254 x 1254); this puts it in its place in the icon
const orca = { scale: 0.058, x: -9.6, y: -4.6 };

// ---- The drawing ----

// A linear gradient goes from one point to another, a radial one from its centre to its radius. Colours are #rrggbb or
// #rrggbbaa.
const styles = {
	shadow: "#00000066",
	outline: "#000000",

	// The database
	drumSide: { from: [17, 0], to: [50, 0], stops: [[0, "#5aaeff"], [50, "#a9dcff"], [130, "#3b8df2"], [255, "#0d3f9f"]] },
	drumTop: { from: [22, 24], to: [46, 34], stops: [[0, "#f2fbff"], [255, "#7cc3ff"]] },
	groove: { from: [17, 0], to: [50, 0], stops: [[0, "#1c5cc0"], [255, "#062563"]] },
	grooveLight: { from: [17, 0], to: [50, 0], stops: [[0, "#d8f1ff"], [80, "#e8f8ff"], [255, "#3f86e0"]] },

	// The orca
	body: { from: [15, 9], to: [28, 33], stops: [[0, "#8a9dc6"], [100, "#414f72"], [255, "#141a2b"]] },
	backFin: { from: [13, 6], to: [23, 12], stops: [[0, "#2a3450"], [255, "#6d7fa6"]] },
	flipper: { from: [18, 22], to: [28, 32], stops: [[0, "#7f92ba"], [255, "#1d2438"]] },
	tail: { from: [13, 43], to: [20, 59], stops: [[0, "#1b2338"], [120, "#64769f"], [255, "#1a2136"]] },
	white: { from: [30, 14], to: [40, 26], stops: [[0, "#ffffff"], [255, "#c3cfe6"]] },
	flank: { from: [6, 26], to: [16, 42], stops: [[0, "#ffffff"], [255, "#b4c2de"]] },
	shine: { from: [9, 20], to: [44, 10], stops: [[0, "#8a9dc6"], [130, "#e6eeff"], [255, "#8a9dc6"]] },
	eyeLight: "#ffffff"
};

const drumOutline = "M17.5 28 C17.5 24 24.5 21.5 33.5 21.5 C42.5 21.5 49.5 24 49.5 28 L49.5 52 C49.5 56 42.5 58.5 33.5 58.5 "
	+ "C24.5 58.5 17.5 56 17.5 52 Z";
const orcaBody = "M1050 356 C1020 290 900 200 740 200 C540 200 360 300 270 460 C200 590 210 760 290 860 "
	+ "C340 920 380 930 394 976 C410 1040 460 1086 518 1094 C488 1040 494 1000 624 990 C590 920 520 880 430 874 "
	+ "C370 820 360 740 410 660 C440 616 560 560 680 510 C840 470 990 440 1050 356 Z";
const orcaBackFin = "M374 142 C386 122 420 128 450 136 C510 152 550 184 584 216 L390 312 C418 268 424 210 374 142 Z";
const orcaFlipper = "M700 406 C600 408 500 480 440 610 C426 640 430 668 470 666 C560 650 640 580 668 510 "
	+ "C680 470 690 440 700 406 Z";

// From the back to the front. "stroke" draws a line along the path instead of filling it; "in" says whose coordinates it has.
// An outline is a stroke behind its object, so half of its width shows.
const shapes = [
	{ style: "shadow", path: "M30 60 C40 62 50 60.5 56 57.5 C61 55 63.5 51.5 63.5 48 C63.5 43 58 39 50 36 L30 50 Z" },

	// The database: a drum of three parts
	{ style: "outline", path: drumOutline, stroke: 4 },
	{ style: "drumSide", path: drumOutline },
	{ style: "drumTop", path: "M17.5 28 C17.5 24 24.5 21.5 33.5 21.5 C42.5 21.5 49.5 24 49.5 28 C49.5 32 42.5 34.5 33.5 34.5 "
		+ "C24.5 34.5 17.5 32 17.5 28 Z" },
	{ style: "groove", path: "M18 36.8 C18.8 40.2 25 42.5 33.5 42.5 C42 42.5 48.2 40.2 49 36.8", stroke: 1 },
	{ style: "grooveLight", path: "M18 37.8 C18.8 41.2 25 43.5 33.5 43.5 C42 43.5 48.2 41.2 49 37.8", stroke: 1 },
	{ style: "groove", path: "M18 44.8 C18.8 48.2 25 50.5 33.5 50.5 C42 50.5 48.2 48.2 49 44.8", stroke: 1 },
	{ style: "grooveLight", path: "M18 45.8 C18.8 49.2 25 51.5 33.5 51.5 C42 51.5 48.2 49.2 49 45.8", stroke: 1 },

	// The orca: the outlines first, so they do not cross it
	{ style: "outline", path: orcaBackFin, in: orca, stroke: 4 },
	{ style: "outline", path: orcaBody, in: orca, stroke: 4 },
	{ style: "backFin", path: orcaBackFin, in: orca },
	{ style: "body", path: orcaBody, in: orca },
	{ style: "tail", path: "M290 860 C340 920 380 930 394 976 C410 1040 460 1086 518 1094 C488 1040 494 1000 624 990 "
		+ "C590 920 520 880 430 874 C380 850 330 850 290 860 Z", in: orca },

	// The white parts: the chin, the patch behind the eye and the flank
	{ style: "white", path: "M1040 374 C980 384 900 380 850 372 C770 366 710 430 676 510 C820 480 990 450 1040 374 Z", in: orca },
	{ style: "white", path: "M668 324 C664 290 720 276 768 278 C820 280 852 298 850 310 C840 336 780 352 740 350 "
		+ "C700 348 670 340 668 324 Z", in: orca },
	{ style: "flank", path: "M284 700 C250 640 270 480 400 478 C460 480 440 540 456 566 C420 620 360 680 376 760 "
		+ "C382 800 400 840 420 862 C370 830 350 780 346 720 C346 690 366 620 340 620 C310 620 300 660 284 700 Z", in: orca },

	// The light on the back
	{ style: "shine", path: "M290 470 C390 310 560 226 740 226 C830 226 900 252 950 290 C880 266 820 258 740 260 C580 264 420 330 290 470 Z", in: orca },

	{ style: "outline", path: orcaFlipper, in: orca, stroke: 2 },
	{ style: "flipper", path: orcaFlipper, in: orca },
	{ style: "outline", path: "M842 342 C842 310 890 310 890 342 C890 374 842 374 842 342 Z", in: orca },
	{ style: "eyeLight", path: "M862 332 C862 320 882 320 882 332 C882 344 862 344 862 332 Z", in: orca }
];

// ---- The format ----

const bytes = [];
const add = (...values) => bytes.push(...values);

// Red, green, blue and opacity
const colour = (text) => [1, 3, 5, 7].map((at) => (at < text.length ? parseInt(text.substr(at, 2), 16) : 255));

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
		// 1: a colour with opacity, 3: one without
		const [red, green, blue, opacity] = colour(style);
		if (opacity < 255)
			add(1, red, green, blue, opacity);
		else
			add(3, red, green, blue);
		continue;
	}

	// 2: a linear gradient. It runs from x = -64 to x = 64; the matrix turns it and puts it in its place.
	const { from, to, stops } = style;
	const x = (to[0] - from[0]) / 128;
	const y = (to[1] - from[1]) / 128;
	add(2, 0, 0x02 | 0x04, stops.length);
	[x, y, -y, x, (from[0] + to[0]) / 2, (from[1] + to[1]) / 2].forEach(addFloat);
	for (const [offset, text] of stops)
		add(offset, ...colour(text).slice(0, 3));
}

// Paths: curves, each point with the control points before and after it. A path that several shapes use is stored once.
const pathKey = (shape) => (shape.in ? "orca " : "") + shape.path;
const pathKeys = [...new Set(shapes.map(pathKey))];
add(pathKeys.length);
for (const key of pathKeys) {
	const { path, in: place = { scale: 1, x: 0, y: 0 } } = shapes.find((shape) => pathKey(shape) === key);
	const points = [];
	for (const [, command, text] of path.matchAll(/([MLC])([^MLCZ]*)/g)) {
		const numbers = text.trim().split(/[ ,]+/).map((number, index) =>
			Number(number) * place.scale + (index % 2 === 0 ? place.x : place.y));
		const last = points[points.length - 1];
		const [x, y] = numbers.slice(-2);
		if (command === "C") {
			last.out = [numbers[0], numbers[1]];
			points.push({ at: [x, y], in: [numbers[2], numbers[3]], out: [x, y] });
		} else {
			points.push({ at: [x, y], in: [x, y], out: [x, y] });
		}
	}

	// In a closed path the last point is the first one again
	const isClosed = path.trim().endsWith("Z");
	const last = points[points.length - 1];
	if (isClosed && Math.hypot(last.at[0] - points[0].at[0], last.at[1] - points[0].at[1]) < 0.01) {
		points[0].in = last.in;
		points.pop();
	}
	add(isClosed ? 0x02 : 0, points.length);
	for (const point of points)
		[...point.at, ...point.in, ...point.out].forEach(addCoordinate);
}

// Shapes: one path each, and for a line its width, with round corners and flat ends
add(shapes.length);
for (const shape of shapes) {
	add(10, styleNames.indexOf(shape.style), 1, pathKeys.indexOf(pathKey(shape)));
	if (shape.stroke)
		add(0x10, 1, 23, shape.stroke + 128, 2, 4);
	else
		add(0);
}

// ---- The output ----

if (process.argv[2] === "--hvif") {
	fs.writeFileSync(process.argv[3], Buffer.from(bytes));
} else {
	const hex = bytes.map((byte) => byte.toString(16).toUpperCase().padStart(2, "0")).join("");
	console.log("// Made by tools/make-icon.js. Do not edit.\n");
	console.log("resource vector_icon array {");
	for (const line of hex.match(/.{1,72}/g))
		console.log(`\t$"${line}"`);
	console.log("};");
}
