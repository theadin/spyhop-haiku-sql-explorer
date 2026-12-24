-- A small made-up shop for the video
CREATE TABLE customers (
	id INT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
	name VARCHAR(60) NOT NULL,
	city VARCHAR(40) NOT NULL
) ENGINE=InnoDB;
CREATE TABLE products (
	id INT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
	name VARCHAR(60) NOT NULL,
	category VARCHAR(30) NOT NULL,
	price DECIMAL(8,2) NOT NULL,
	stock INT NOT NULL DEFAULT 0
) ENGINE=InnoDB;
CREATE TABLE orders (
	id INT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
	customer_id INT UNSIGNED NOT NULL,
	product_id INT UNSIGNED NOT NULL,
	quantity INT NOT NULL DEFAULT 1,
	ordered_at DATETIME NOT NULL,
	CONSTRAINT fk_orders_customer FOREIGN KEY (customer_id) REFERENCES customers (id),
	CONSTRAINT fk_orders_product FOREIGN KEY (product_id) REFERENCES products (id)
) ENGINE=InnoDB;
CREATE VIEW sales AS
	SELECT p.name, SUM(o.quantity) AS sold FROM orders o JOIN products p ON p.id = o.product_id GROUP BY p.name;

INSERT INTO customers (name, city) VALUES ('Sample customer 1', 'Oslo'), ('Sample customer 2', 'Lisbon'),
	('Sample customer 3', 'Kyoto'), ('Sample customer 4', 'Toronto');
INSERT INTO products (name, category, price, stock) VALUES
	('Espresso machine', 'Kitchen', 249.00, 12), ('Coffee grinder', 'Kitchen', 89.90, 30), ('Tea kettle', 'Kitchen', 34.50, 45),
	('Desk lamp', 'Office', 42.00, 25), ('Notebook', 'Office', 4.95, 310), ('Fountain pen', 'Office', 28.00, 60),
	('Backpack', 'Travel', 74.90, 18), ('Water bottle', 'Travel', 16.00, 120), ('Travel mug', 'Travel', 19.90, 85),
	('Garden hose', 'Garden', 31.00, 22), ('Watering can', 'Garden', 14.50, 40), ('Plant pot', 'Garden', 9.90, 150);
INSERT INTO orders (customer_id, product_id, quantity, ordered_at) VALUES (1, 1, 1, '2026-12-01 09:12:00'),
	(2, 5, 10, '2026-12-02 14:30:00'), (3, 2, 1, '2026-12-03 11:05:00'), (4, 8, 2, '2026-12-03 16:44:00'),
	(1, 12, 6, '2026-12-05 10:20:00'), (3, 9, 1, '2026-12-08 18:01:00');
