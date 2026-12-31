# Dataset name

A short description of what this dataset contains.

## Source

Where the data comes from and how it is collected.

## Update frequency

How often the data is updated.

## Fields

| Field     | Type    | Description                |
|-----------|---------|----------------------------|
| `id`      | integer | Unique record identifier   |
| `product` | text    | Product name               |
| `price`   | decimal | Price in USD per kg        |

## Example

```json
{ "id": 1, "product": "Coffee", "price": 2.5 }
```

## Usage

```bash
curl -H "x-api-key: YOUR_API_KEY" https://YOUR_SERVER/api/data
```

## Contact

your-email@example.com
