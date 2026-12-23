# python -m slope opens the deck of the current folder, or creates one
from slope import DeckLoader

if __name__ == "__main__":
    deck = DeckLoader()
    deck.init("slope", "deck.yaml")
    deck.run()
