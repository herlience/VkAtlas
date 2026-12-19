#include "VKALexer.hpp"
#include <array>
#include <algorithm>

namespace VKA::PARSER::LEXER {
	std::vector<VKA::DATA::Token> VKALexer::tokenize(const std::string& sourcecode, const std::string& filepath, const VKA::DATA::GraphContext& context) {
		m_source = sourcecode;
		m_cursor = 0;
		line = 1;
		column = 1;
		tokens.clear();

		while (m_cursor < m_source.length()) {
			char c = m_source[m_cursor];

			if (isCharSpace(c)) {
				advance();
				continue;
			}

			if (c == '\n') {
				line++;
				column = 1;
				m_cursor++;
				continue;
			}

			if (c == '/') {
				if (peeknext() == '/') { 
					while (m_cursor < m_source.length() && peek() != '\n') {
						advance();
					}
					continue;
				}
				else if (peeknext() == '*') { 
					advance(); advance();
					while (m_cursor < m_source.length()) {
						if (peek() == '\n') { line++; column = 1; }
						if (peek() == '*' && peeknext() == '/') {
							advance(); advance();
							break;
						}
						advance();
					}
					continue;
				}
				else {
					const uint32_t start = static_cast<uint32_t>(m_cursor);
					advance();
					addToken(VKA::DATA::Tokentype::Operator, "/", filepath, m_cursor, start);
					continue;
				}
			}

			uint32_t tokenstartbyte = static_cast<uint32_t>(m_cursor);

			if (c == '-' && peeknext() == '>') {
				advance(); advance();
				addToken(VKA::DATA::Tokentype::Operator, "->", filepath, m_cursor, tokenstartbyte);
				continue;
			}
			if (c == ':' && peeknext() == ':') {
				advance(); advance();
				addToken(VKA::DATA::Tokentype::Operator, "::", filepath, m_cursor, tokenstartbyte);
				continue;
			}

			if (c == '{' || c == '[' || c == ']' || c == '}' || c == '.' || c == '=' ||
				c == '(' || c == ')' || c == ';' || c == ',' || c == '*' || c == '+' || c == '-') {
				advance();
				addToken(VKA::DATA::Tokentype::Operator, std::string(1, c), filepath, m_cursor, tokenstartbyte);
				continue;
			}

			if (c == '"') {
				parseString(filepath, tokenstartbyte);
				continue;
			}

			if (isalpha(c) || c == '_') {
				parseVk(context, filepath, tokenstartbyte);
				continue;
			}

			if (c == '<') {
				advance();
				if (match('<')) addToken(VKA::DATA::Tokentype::Operator, "<<", filepath, m_cursor, tokenstartbyte);
				else if (match('=')) addToken(VKA::DATA::Tokentype::Operator, "<=", filepath, m_cursor, tokenstartbyte);
				else addToken(VKA::DATA::Tokentype::Operator, "<", filepath, m_cursor, tokenstartbyte);
				continue;
			}

			if (c == '>') {
				advance();
				if (match('>')) addToken(VKA::DATA::Tokentype::Operator, ">>", filepath, m_cursor, tokenstartbyte);
				else if (match('=')) addToken(VKA::DATA::Tokentype::Operator, ">=", filepath, m_cursor, tokenstartbyte);
				else addToken(VKA::DATA::Tokentype::Operator, ">", filepath, m_cursor, tokenstartbyte);
				continue;
			}

			if (c == '&') {
				advance();
				if (match('&')) addToken(VKA::DATA::Tokentype::Operator, "&&", filepath, m_cursor, tokenstartbyte);
				else addToken(VKA::DATA::Tokentype::Operator, "&", filepath, m_cursor, tokenstartbyte);
				continue;
			}

			if (c == '|') {
				advance();
				if (match('|')) addToken(VKA::DATA::Tokentype::Operator, "||", filepath, m_cursor, tokenstartbyte);
				else addToken(VKA::DATA::Tokentype::Operator, "|", filepath, m_cursor, tokenstartbyte);
				continue;
			}

			if (c == '#') {
				std::string directive;
				directive.push_back(c);
				while (m_cursor < m_source.length()) {
					char current = peek();
					if (current == '\\') {
						directive.push_back(advance());
						if (m_cursor < m_source.length() && peek() == '\r') directive.push_back(advance());
						if (m_cursor < m_source.length() && peek() == '\n') directive.push_back(advance());
						continue;
					}
					if (current == '\n' || current == '\r') break;
					directive.push_back(advance());
				}
				addToken(VKA::DATA::Tokentype::Macro, directive, filepath, m_cursor, tokenstartbyte);
				continue;
			}

			if (isDigit(c)) {
				parseDigit(filepath, tokenstartbyte);
				continue;
			}

			advance();
		}

		return tokens;
	}

	// PRIVATE FUNCTIONS

	bool VKALexer::isCharSpace(char c) {
		return (c == ' ' || c == '\t' || c == '\r');
	}

	bool VKALexer::isDigit(char c) {
		return (c >= '0' && c <= '9');
	}

	char VKALexer::advance() {
		char c = m_source[m_cursor];
		m_cursor++;
		column++;
		return c;
	}

	char VKALexer::peek() const {
		if (m_cursor >= m_source.length()) return '\0';
		return m_source[m_cursor];
	}

	char VKALexer::peeknext() const {
		if (m_cursor + 1 >= m_source.length()) return '\0';
		return m_source[m_cursor + 1];
	}

	bool VKALexer::match(char expected) {
		if (m_cursor >= m_source.length()) return false;
		if (m_source[m_cursor] != expected) return false;

		m_cursor++;
		column++;
		return true;
	}

	void VKALexer::addToken(VKA::DATA::Tokentype type, const std::string& text, const std::string& filepath, size_t& cursor, uint32_t tokenstartbyte) {
		VKA::DATA::Token t;
		t.type = type;
		t.filepath = filepath;
		t.text = text;
		t.line = line;
		t.column = column;
		t.startByte = tokenstartbyte;
		t.endByte = static_cast<uint32_t>(cursor);

		tokens.push_back(t);
	}

	void VKALexer::parseVk(const VKA::DATA::GraphContext& context, const std::string& filepath, uint32_t tokenstartbyte) {
		std::string kelime;

		while (m_cursor < m_source.length()) {
			char c = m_source[m_cursor];
			if (c == ' ' || c == '\n' || c == '\t' || c == '\r' ||
				c == '{' || c == '}' || c == '[' || c == ']' ||
				c == ';' || c == '(' || c == ')' || c == '<' || c == '>' ||
				c == '.' || c == '=' || c == ',' || c == '*' || c == '&' ||
				c == '+' || c == '-' || c == '/' || c == ':' || c == '|' || c == '!') {
				break;
			}
			kelime.push_back(c);
			advance();
		}

		if (kelime.empty()) return;

		bool isVulkanPrefix = (kelime.size() >= 2) &&
			((kelime[0] == 'v' && kelime[1] == 'k') ||
				(kelime[0] == 'V' && kelime[1] == 'k') ||
				(kelime[0] == 'V' && kelime[1] == 'K'));

		if (isVulkanPrefix) {
			if (context.commandspecs.find(kelime) != context.commandspecs.end()) {
				addToken(VKA::DATA::Tokentype::Vkcommand, kelime, filepath, m_cursor, tokenstartbyte);
				return;
			}
			if (context.enumspecs.find(kelime) != context.enumspecs.end()) {
				addToken(VKA::DATA::Tokentype::Vkenum, kelime, filepath, m_cursor, tokenstartbyte);
				return;
			}
			if (context.typespecs.find(kelime) != context.typespecs.end()) {
				addToken(VKA::DATA::Tokentype::Vktype, kelime, filepath, m_cursor, tokenstartbyte);
				return;
			}
		}

		addToken(VKA::DATA::Tokentype::Identifier, kelime, filepath, m_cursor, tokenstartbyte);
	}

	void VKALexer::parseString(const std::string& filepath, uint32_t tokenstartbyte) {
		advance(); 
		std::string strcontext;

		while (m_cursor < m_source.length()) {
			char c = peek();

			if (c == '"') {
				advance();
				break;
			}

			if (c == '\n') break;

			if (c == '\\') {
				advance();
				char next = peek();
				if (next == 'n') { strcontext.push_back('\n'); advance(); continue; }
				if (next == 't') { strcontext.push_back('\t'); advance(); continue; }
				if (next == '"') { strcontext.push_back('"'); advance(); continue; }
				if (next == '\\') { strcontext.push_back('\\'); advance(); continue; }
			}

			strcontext.push_back(advance());
		}

		addToken(VKA::DATA::Tokentype::StringLiteral, strcontext, filepath, m_cursor, tokenstartbyte);
	}

	void VKALexer::parseDigit(const std::string& filepath, uint32_t tokenstartbyte) {
		std::string digit;
		bool isfloat = false;

		while (m_cursor < m_source.length()) {
			char c = peek();

			if (isDigit(c)) {
				digit.push_back(advance());
			}
			else if (c == '.' && !isfloat) {
				isfloat = true;
				digit.push_back(advance());
			}
			else if ((c == 'f' || c == 'F' || c == 'u' || c == 'U') && isfloat) {
				digit.push_back(advance()); 
				break;
			}
			else {
				break;
			}
		}

		if (isfloat) {
			addToken(VKA::DATA::Tokentype::FloatLiteral, digit, filepath, m_cursor, tokenstartbyte);
		}
		else {
			addToken(VKA::DATA::Tokentype::IntegerLiteral, digit, filepath, m_cursor, tokenstartbyte);
		}
	}
}
